// SPDX-License-Identifier: GPL-3.0-only
// The host C++ facade (fm1cpc.hpp): the register state and its frame list, the Song's storage and accessors,
// and ExportYM6 to a file and to memory, tied to a replay of the song with the C player.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <thread>
#include <vector>
#include "check.h"
#include "../../firmware/src/trk/fm1cpc.hpp"
extern "C" {
#include "../../firmware/src/trk/player.h"
}

using namespace fm1cpc;

song_t song;                                   // the player's: the facade plays through it

typedef std::vector<std::array<std::uint8_t, 16>> Frames;

static const char *kOut = "build/host/fm1cpc_test_out.ym";

// ---------------------------------------------------------------------------------------- helpers
static void FillEnv(env_t *e, int kind, int loop, int speed, std::initializer_list<int> v)
{
    std::memset(e, 0, sizeof(*e));
    e->len = static_cast<std::uint8_t>(v.size());
    e->loop = static_cast<std::uint8_t>(loop);
    e->speed = static_cast<std::uint8_t>(speed);
    int k = 0;
    for (int x : v)
        e->v[k++] = static_cast<std::int16_t>(x);
    env_clamp(e, kind);
}

static void Put(Song &s, int pat, int ch, int row, int note, int ins, int fx0 = 0)
{
    cell_t *c = song_cell_w(&s.Raw(), pat, ch, row);
    c->note = static_cast<std::uint8_t>(note);
    c->ins = static_cast<std::uint8_t>(ins);
    c->fx[0] = static_cast<std::uint16_t>(fx0);
}

static Song Tune()
{
    Song s;
    song_t &r = s.Raw();
    s.SetRows(16);
    s.SetSpeed(4);
    s.SetTempo(60);
    s.SetClock(CLK_ST);
    s.SetName("Facade tune");
    s.SetAuthor("FM1");
    s.SetComment("made by fm1cpc_test");
    ins_t *in = &r.ins[50];
    ins_init(in);
    in->mode = LINK_SOFT;
    FillEnv(&in->volumeEnv, ENV_VOL, 2, 0, {15, 13, 11, 9, 8});
    in = &r.ins[51];
    ins_init(in);
    in->mode = LINK_NOSOFT;
    FillEnv(&in->noiseEnv, ENV_NOISE, 0, 0, {8, 14, 20});
    in = &r.ins[52];
    ins_init(in);
    in->mode = LINK_HARD;
    in->useHardwareEnvelope = 1;
    in->hwEnvelopeShape = 10;
    r.nord = 3;
    r.ord[1].pat = 1;
    r.ord[2].pat = 0;
    r.ord[2].height = 8;
    r.loop = 1;
    for (int row = 0; row < 16; row += 4)
        Put(s, 0, 0, row, 50 + row, 50);
    for (int row = 0; row < 16; row += 2)
        Put(s, 0, 1, row, 60, 51);
    Put(s, 0, 2, 0, 38, 52);
    Put(s, 0, 2, 8, 45, 52);
    Put(s, 1, 0, 0, 58, 50, fx_make(FX_SPEED, 3));
    Put(s, 1, 1, 4, 62, 51);
    Put(s, 1, 2, 2, 40, 52);
    Put(s, 1, 2, 10, 42, 52);
    return s;
}

// the song played with the C player, one frame per tick, the way player_test.c does it
static Frames *g_frames;
static void CollectHook(const std::uint8_t reg[16])
{
    std::array<std::uint8_t, 16> f;
    std::copy(reg, reg + 16, f.begin());
    g_frames->push_back(f);
}

static Frames Replay(const Song &s, std::uint32_t extra = 0)
{
    Frames out;
    std::memcpy(&::song, &s.Raw(), sizeof(song_t));
    g_frames = &out;
    player_init(48000);
    player.frame_hook = CollectHook;
    player.stop_at_end = extra == 0;
    player_post(PC_PLAY, 0, 0, 0);
    player_run_commands();
    while (out.size() < 1000000) {
        player_step();
        if (extra == 0 ? !player.playing : player.loops > extra)
            break;
    }
    player.frame_hook = nullptr;
    player.stop_at_end = 0;
    player_post(PC_STOP, 0, 0, 0);
    player_run_commands();
    return out;
}

struct Parsed {
    bool ok = false;
    std::uint32_t frames = 0, attr = 0, clock = 0, rate = 0, loop = 0;
    std::string name, author, comment;
    Frames f;
};

static std::uint32_t Be(const std::uint8_t *p, int n)
{
    std::uint32_t v = 0;
    for (int i = 0; i < n; i++)
        v = v << 8 | p[i];
    return v;
}

static Parsed Parse(const std::vector<std::uint8_t> &b)
{
    Parsed y;
    if (b.size() < 44 || std::memcmp(b.data(), "YM6!LeOnArD!", 12) != 0)
        return y;
    y.frames = Be(&b[12], 4);
    y.attr = Be(&b[16], 4);
    y.clock = Be(&b[22], 4);
    y.rate = Be(&b[26], 2);
    y.loop = Be(&b[28], 4);
    if (Be(&b[20], 2) != 0 || Be(&b[32], 2) != 0)
        return y;
    std::size_t pos = 34;
    std::string *str[3] = {&y.name, &y.author, &y.comment};
    for (std::string *s : str) {
        while (pos < b.size() && b[pos])
            *s += static_cast<char>(b[pos++]);
        if (pos++ >= b.size())
            return y;
    }
    if (pos + static_cast<std::size_t>(y.frames) * 16 + 4 != b.size() || std::memcmp(&b[b.size() - 4], "End!", 4) != 0)
        return y;
    y.f.resize(y.frames);
    for (std::uint32_t i = 0; i < y.frames; i++)
        for (std::uint32_t r = 0; r < 16; r++)
            y.f[i][r] = (y.attr & 1) ? b[pos + r * y.frames + i] : b[pos + i * 16 + r];
    y.ok = true;
    return y;
}

static std::vector<std::uint8_t> ReadFile(const char *path)
{
    std::vector<std::uint8_t> v;
    FILE *f = std::fopen(path, "rb");
    if (!f)
        return v;
    int c;
    while ((c = std::fgetc(f)) != EOF)
        v.push_back(static_cast<std::uint8_t>(c));
    std::fclose(f);
    return v;
}

static bool Exists(const char *path)
{
    FILE *f = std::fopen(path, "rb");
    if (f)
        std::fclose(f);
    return f != nullptr;
}

// ----------------------------------------------------------------------------------- YM2149State
static void TestState()
{
    YM2149State y;
    YM2149State::Frame f = y.ToFrame();
    CHECK_EQ(f[7], 0x3F);
    CHECK_EQ(f[13], 0xFF);
    for (int r : {0, 1, 2, 3, 4, 5, 6, 8, 9, 10, 11, 12, 14, 15})
        CHECK_EQ(f[r], 0);
    CHECK_EQ(y.Registers()[13], 0);
    CHECK(y.Frames().empty());

    y.SetTone(0, 0x1234);                      // 12 bits
    y.SetTone(1, 0x0ABC);
    y.SetTone(2, 1);
    CHECK_EQ(y.Registers()[0], 0x34);
    CHECK_EQ(y.Registers()[1], 0x02);
    CHECK_EQ(y.Registers()[2], 0xBC);
    CHECK_EQ(y.Registers()[3], 0x0A);
    CHECK_EQ(y.Registers()[4], 0x01);
    CHECK_EQ(y.Registers()[5], 0x00);
    CHECK_EQ(y.Tone(0), 0x234);
    CHECK_EQ(y.Tone(1), 0xABC);
    CHECK_EQ(y.Tone(2), 1);
    y.SetTone(3, 0xFFF);                       // no such channel: nothing changes
    y.SetTone(-1, 0xFFF);
    CHECK_EQ(y.Tone(3), 0);
    CHECK_EQ(y.Tone(-1), 0);
    CHECK_EQ(y.Registers()[6], 0);

    y.SetNoise(0x3F);                          // 5 bits
    CHECK_EQ(y.Registers()[6], 0x1F);
    CHECK_EQ(y.Noise(), 0x1F);

    y.SetMixer(1, true, false);                // B's tone open, its noise closed
    CHECK_EQ(y.Registers()[7], 0x3D);
    y.SetMixer(0, true, true);
    CHECK_EQ(y.Registers()[7], 0x34);
    y.SetMixer(2, false, true);
    CHECK_EQ(y.Registers()[7], 0x14);
    y.SetMixer(0, false, false);
    CHECK_EQ(y.Registers()[7], 0x1D);
    y.SetMixer(7, true, true);                 // ignored
    CHECK_EQ(y.Registers()[7], 0x1D);

    y.SetVolume(0, 9);
    y.SetVolume(1, 15);
    y.SetVolume(2, 16);
    CHECK_EQ(y.Volume(0), 9);
    CHECK_EQ(y.Volume(1), 15);
    CHECK_EQ(y.Volume(2), 0x10);               // the hardware envelope
    y.SetVolume(0, 1000);
    CHECK_EQ(y.Volume(0), 0x10);
    y.SetVolume(3, 5);
    CHECK_EQ(y.Registers()[11], 0);

    // the envelope: the period always, the shape written only when asked
    y.SetEnvelope(0x1234, 0x1A, false);
    CHECK_EQ(y.EnvelopePeriod(), 0x1234);
    CHECK_EQ(y.Registers()[11], 0x34);
    CHECK_EQ(y.Registers()[12], 0x12);
    CHECK_EQ(y.Registers()[13], 0x0A);         // the shape is held, 4 bits
    CHECK(!y.EnvelopeWritten());
    CHECK_EQ(y.ToFrame()[13], 0xFF);           // but not written in this frame
    y.SetEnvelope(0x1234, 0x0A, true);
    CHECK(y.EnvelopeWritten());
    CHECK_EQ(y.ToFrame()[13], 0x0A);
    CHECK_EQ(y.ToFrame()[14], 0);
    CHECK_EQ(y.ToFrame()[15], 0);

    // Commit keeps the frame and starts the next one
    YM2149State::Frame first = y.ToFrame();
    y.Commit();
    CHECK_EQ(y.Frames().size(), 1);
    CHECK(y.Frames()[0] == first);
    CHECK(!y.EnvelopeWritten());
    CHECK_EQ(y.ToFrame()[13], 0xFF);
    CHECK_EQ(y.Registers()[13], 0x0A);         // the shape stays
    y.SetTone(0, 5);
    y.Commit();
    CHECK_EQ(y.Frames().size(), 2);
    CHECK_EQ(y.Frames()[1][0], 5);
    CHECK_EQ(y.Frames()[1][13], 0xFF);
    CHECK_EQ(y.Frames()[0][0], 0x34);          // the first one is not touched
    y.ClearFrames();
    CHECK(y.Frames().empty());
    CHECK_EQ(y.Tone(0), 5);                    // the registers are not

    y.Commit();
    y.Reset();
    CHECK(y.Frames().empty());
    CHECK(y.ToFrame() == YM2149State().ToFrame());
    CHECK_EQ(y.ToFrame()[7], 0x3F);
    CHECK_EQ(y.Registers()[13], 0);
}

// the state rebuilt from the frames of a song gives the same frames: the facade says what the player says
static void TestStateFromPlayer()
{
    Song s = Tune();
    Frames ref = Replay(s);
    CHECK(ref.size() > 100);
    YM2149State y;
    for (const auto &f : ref) {
        for (int c = 0; c < 3; c++) {
            y.SetTone(c, static_cast<std::uint32_t>(f[2 * c] | (f[2 * c + 1] << 8)));
            y.SetMixer(c, !(f[7] & (1 << c)), !(f[7] & (8 << c)));
            y.SetVolume(c, (f[8 + c] & 0x10) ? 16u : f[8 + c]);
        }
        y.SetNoise(f[6]);
        y.SetEnvelope(static_cast<std::uint32_t>(f[11] | (f[12] << 8)), f[13] == 0xFF ? 0u : f[13], f[13] != 0xFF);
        y.Commit();
    }
    CHECK(y.Frames() == ref);
    bool hw = false, written = false;
    for (const auto &f : ref) {
        hw = hw || (f[8] & 0x10) || (f[9] & 0x10) || (f[10] & 0x10);
        written = written || f[13] != 0xFF;
    }
    CHECK(hw && written);
}

// ----------------------------------------------------------------------------------------- Song
static void TestSong()
{
    Song s;
    CHECK_EQ(s.Tempo(), 50);
    CHECK_EQ(s.Speed(), 6);
    CHECK_EQ(s.Rows(), 64);
    CHECK_EQ(s.Clock(), CLK_CPC);
    CHECK_EQ(s.ClockHz(), 1000000);
    CHECK_EQ(s.Positions(), 1);
    CHECK_EQ(s.LoopPosition(), 0);
    CHECK(s.Name().empty() && s.Author().empty() && s.Comment().empty());

    CHECK(s.SetTempo(300) && s.Tempo() == 300);
    CHECK(s.SetTempo(1) && s.Tempo() == 1);
    CHECK(!s.SetTempo(0) && !s.SetTempo(301) && !s.SetTempo(-5) && s.Tempo() == 1);
    CHECK(s.SetSpeed(255) && s.Speed() == 255);
    CHECK(!s.SetSpeed(0) && !s.SetSpeed(256) && s.Speed() == 255);
    CHECK(s.SetRows(128) && s.Rows() == 128);
    CHECK(s.SetRows(1) && s.Rows() == 1);
    CHECK(!s.SetRows(0) && !s.SetRows(129) && s.Rows() == 1);
    static const std::uint32_t HZ[] = {1000000, 1773400, 2000000, 1789773, 1750000};
    for (int c = 0; c < NCLK; c++) {
        CHECK(s.SetClock(c));
        CHECK_EQ(s.Clock(), c);
        CHECK_EQ(s.ClockHz(), HZ[c]);
    }
    CHECK(!s.SetClock(NCLK) && !s.SetClock(-1) && s.Clock() == NCLK - 1);

    s.SetName("A title");
    CHECK(s.Name() == "A title");
    s.SetName(std::string(100, 'x'));            // cut to the model's size, the terminator kept
    CHECK_EQ(s.Name().size(), TITLE_LEN - 1);
    s.SetAuthor(std::string(100, 'y'));
    CHECK_EQ(s.Author().size(), TITLE_LEN - 1);
    s.SetComment(std::string(100, 'z'));
    CHECK_EQ(s.Comment().size(), COMMENT_LEN - 1);
    s.SetName("short");                          // the rest of the old one is gone
    CHECK(s.Name() == "short");
    CHECK_EQ(std::strlen(s.Raw().title), 5);
    s.SetName("");
    CHECK(s.Name().empty());
    std::memset(s.Raw().title, 'q', sizeof(s.Raw().title));      // no terminator: bounded
    CHECK_EQ(s.Name().size(), TITLE_LEN);

    // the stream: what is saved loads back and saves the same, the song's data included
    Song t = Tune();
    std::vector<std::uint8_t> a = t.Save();
    CHECK(a.size() > 100);
    CHECK(std::memcmp(a.data(), "FM1C", 4) == 0);
    Song u;
    CHECK(u.Load(a));
    CHECK(u.Save() == a);
    CHECK(u.Name() == "Facade tune" && u.Author() == "FM1" && u.Comment() == "made by fm1cpc_test");
    CHECK_EQ(u.Tempo(), 60);
    CHECK_EQ(u.Speed(), 4);
    CHECK_EQ(u.Rows(), 16);
    CHECK_EQ(u.Clock(), CLK_ST);
    CHECK_EQ(u.Positions(), 3);
    CHECK_EQ(u.LoopPosition(), 1);
    const cell_t *c = song_cell_ro(&u.Raw(), 1, 0, 0);
    CHECK(c && c->note == 58 && c->ins == 50 && fx_type(c->fx[0]) == FX_SPEED && fx_value(c->fx[0]) == 3);
    // bytes after the song are ignored
    std::vector<std::uint8_t> padded = a;
    padded.insert(padded.end(), 16, 0xEE);
    Song v;
    CHECK(v.Load(padded) && v.Save() == a);

    // a bad stream leaves the song as it was
    Song w = Tune();
    std::vector<std::uint8_t> before = w.Save();
    CHECK(!w.Load(nullptr, 0));
    CHECK(!w.Load(std::vector<std::uint8_t>()));
    CHECK(!w.Load(nullptr, 5));
    CHECK(!w.Load(std::vector<std::uint8_t>(a.begin(), a.begin() + 3)));
    CHECK(!w.Load(std::vector<std::uint8_t>(a.begin(), a.end() - 1)));
    CHECK(!w.Load(std::vector<std::uint8_t>(a.begin(), a.begin() + a.size() / 2)));
    std::vector<std::uint8_t> bad = a;
    bad[0] = 'X';
    CHECK(!w.Load(bad));
    std::vector<std::uint8_t> junk(500);
    for (std::size_t i = 0; i < junk.size(); i++)
        junk[i] = static_cast<std::uint8_t>(i * 37 + 11);
    CHECK(!w.Load(junk));
    CHECK(w.Save() == before);

    // copies are their own
    Song x = t;
    x.SetName("changed");
    x.SetTempo(100);
    song_cell_w(&x.Raw(), 0, 0, 1)->note = 77;
    CHECK(t.Name() == "Facade tune" && t.Tempo() == 60);
    CHECK(song_cell_ro(&t.Raw(), 0, 0, 1) == nullptr || song_cell_ro(&t.Raw(), 0, 0, 1)->note == 0);
    Song y;
    y = x;
    CHECK(y.Save() == x.Save());
    Song &same = y;
    y = same;                                    // self-assignment is harmless
    CHECK(y.Save() == x.Save());
    y.Init();
    CHECK_EQ(y.Tempo(), 50);
    CHECK(x.Name() == "changed");
    x.Swap(y);
    CHECK_EQ(x.Tempo(), 50);
    CHECK_EQ(y.Tempo(), 100);
    CHECK(&x.Raw() != &y.Raw());

    // rows: the tracks are cut or extended with the song
    Song z = Tune();
    CHECK(z.SetRows(8));
    CHECK(song_cell_ro(&z.Raw(), 0, 0, 7) != nullptr);
    CHECK_EQ(z.Rows(), 8);
    CHECK(z.SetRows(32));
    CHECK_EQ(z.Rows(), 32);
}

// --------------------------------------------------------------------------------------- export
static void TestExport()
{
    Song s = Tune();
    Frames ref = Replay(s);
    YM6Result r;
    std::vector<std::uint8_t> out = ExportYM6(s, YM6Options(), &r);
    CHECK_EQ(r.status, YM6_OK);
    CHECK_EQ(r.frames, ref.size());
    CHECK_EQ(r.bytes, out.size());
    CHECK_EQ(r.clock, 2000000);
    CHECK_EQ(r.rate, 60);
    Parsed p = Parse(out);
    CHECK(p.ok);
    CHECK_EQ(p.attr, 1);
    CHECK_EQ(p.clock, 2000000);
    CHECK_EQ(p.rate, 60);
    CHECK_EQ(p.frames, ref.size());
    CHECK(p.f == ref);
    CHECK(p.name == "Facade tune" && p.author == "FM1" && p.comment == "made by fm1cpc_test");
    // the loop position 1 starts after position 0's 16 rows of 4 ticks
    CHECK_EQ(p.loop, 64);
    CHECK_EQ(r.loop_frame, 64);
    CHECK(ExportYM6(s) == out);                   // the short form; the same twice

    // the frame list of YM2149State is the file's
    YM2149State y;
    for (const auto &f : p.f) {
        for (int c = 0; c < 3; c++) {
            y.SetTone(c, static_cast<std::uint32_t>(f[2 * c] | (f[2 * c + 1] << 8)));
            y.SetMixer(c, !(f[7] & (1 << c)), !(f[7] & (8 << c)));
            y.SetVolume(c, (f[8 + c] & 0x10) ? 16u : f[8 + c]);
        }
        y.SetNoise(f[6]);
        y.SetEnvelope(static_cast<std::uint32_t>(f[11] | (f[12] << 8)), f[13] == 0xFF ? 0u : f[13], f[13] != 0xFF);
        y.Commit();
    }
    CHECK(y.Frames() == p.f);

    // options
    YM6Options o;
    o.interleaved = false;
    o.name = "Other name";
    o.author = std::string(300, 'a');
    o.comment = "";
    std::vector<std::uint8_t> flat = ExportYM6(s, o, &r);
    CHECK_EQ(r.status, YM6_OK);
    Parsed q = Parse(flat);
    CHECK(q.ok);
    CHECK_EQ(q.attr, 0);
    CHECK(q.f == ref);
    CHECK(q.name == "Other name");
    CHECK_EQ(q.author.size(), YM6_STR_MAX);
    CHECK(q.comment.empty());
    CHECK_EQ(flat.size(), r.bytes);
    o = YM6Options();
    o.extra_loops = 2;
    std::vector<std::uint8_t> loops = ExportYM6(s, o, &r);
    Parsed l = Parse(loops);
    CHECK(l.ok);
    CHECK_EQ(l.frames, ref.size() + 2 * (ref.size() - 64));
    CHECK_EQ(l.loop, 64);
    CHECK(l.f == Replay(s, 2));
    o = YM6Options();
    o.max_frames = static_cast<std::uint32_t>(ref.size());
    CHECK(!ExportYM6(s, o, &r).empty() && r.status == YM6_OK);
    o.max_frames = static_cast<std::uint32_t>(ref.size() - 1);
    CHECK(ExportYM6(s, o, &r).empty());
    CHECK_EQ(r.status, YM6_E_TOO_LONG);

    // a file: the same bytes
    std::remove(kOut);
    CHECK(ExportYM6(s, kOut, YM6Options(), &r));
    CHECK_EQ(r.status, YM6_OK);
    CHECK(ReadFile(kOut) == out);
    CHECK(ExportYM6(s, kOut));                    // overwritten
    CHECK(ReadFile(kOut) == out);
    o = YM6Options();
    o.interleaved = false;
    CHECK(ExportYM6(s, kOut, o));
    Parsed fp = Parse(ReadFile(kOut));
    CHECK(fp.ok && fp.attr == 0 && fp.f == ref);
    std::remove(kOut);

    // the errors: no file is left, the vector is empty
    o = YM6Options();
    o.max_frames = 10;
    CHECK(!ExportYM6(s, kOut, o, &r));
    CHECK_EQ(r.status, YM6_E_TOO_LONG);
    CHECK(!Exists(kOut));
    CHECK(!ExportYM6(s, "build/host/no_such_dir/x.ym", YM6Options(), &r));
    CHECK_EQ(r.status, YM6_E_SINK);
    CHECK(!ExportYM6(s, static_cast<const char *>(nullptr), YM6Options(), &r));
    CHECK_EQ(r.status, YM6_E_ARG);
    CHECK(!ExportYM6(s, "", YM6Options(), &r));
    CHECK_EQ(r.status, YM6_E_ARG);
    CHECK(ExportYM6(s, kOut, YM6Options(), nullptr));
    std::remove(kOut);

    // a song that went through the stream exports the same
    Song t;
    CHECK(t.Load(s.Save()));
    CHECK(ExportYM6(t) == out);
    Song c = s;
    CHECK(ExportYM6(c) == out);
    // and one with another clock and rate, the empty one
    Song e;
    e.SetClock(CLK_ZX);
    e.SetTempo(100);
    YM6Result er;
    std::vector<std::uint8_t> eo = ExportYM6(e, YM6Options(), &er);
    Parsed ep = Parse(eo);
    CHECK(ep.ok);
    CHECK_EQ(ep.frames, 64 * 6);
    CHECK_EQ(ep.clock, 1773400);
    CHECK_EQ(ep.rate, 100);
    CHECK_EQ(er.loop_frame, 0);
}

// the player's own song is the caller's again after an export, and the song given is not changed
static void TestGlobals()
{
    song_init(&::song);
    std::strcpy(::song.title, "GLOBAL");
    ::song.tempo = 123;
    ::song.nord = 5;
    static song_t saved;
    std::memcpy(&saved, &::song, sizeof(song_t));
    Song s = Tune();
    std::vector<std::uint8_t> before = s.Save();
    CHECK(!ExportYM6(s).empty());
    CHECK(std::memcmp(&saved, &::song, sizeof(song_t)) == 0);
    YM6Options o;
    o.max_frames = 3;
    CHECK(ExportYM6(s, o).empty());                // also when it fails
    CHECK(std::memcmp(&saved, &::song, sizeof(song_t)) == 0);
    CHECK(!ExportYM6(s, "build/host/no_such_dir/x.ym"));
    CHECK(std::memcmp(&saved, &::song, sizeof(song_t)) == 0);
    CHECK(s.Save() == before);
    CHECK(!player.playing);
}

static void TestThreads()
{
    std::vector<Song> songs;
    songs.push_back(Tune());
    songs.push_back(Song());
    songs.push_back(Tune());
    songs[2].SetTempo(75);
    songs[2].SetClock(CLK_MSX);
    std::vector<std::vector<std::uint8_t>> want;
    for (const Song &s : songs)
        want.push_back(ExportYM6(s));
    std::vector<std::vector<std::uint8_t>> got(12);
    std::vector<std::thread> th;
    for (std::size_t i = 0; i < got.size(); i++)
        th.emplace_back([&, i] { got[i] = ExportYM6(songs[i % songs.size()]); });
    for (std::thread &t : th)
        t.join();
    for (std::size_t i = 0; i < got.size(); i++)
        CHECK(got[i] == want[i % songs.size()] && !got[i].empty());
}

int main()
{
    TestState();
    TestStateFromPlayer();
    TestSong();
    TestExport();
    TestGlobals();
    TestThreads();
    return check_done("fm1cpc");
}
