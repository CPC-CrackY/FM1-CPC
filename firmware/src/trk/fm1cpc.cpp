// SPDX-License-Identifier: GPL-3.0-only
// FM1-CPC-Tracker: the host-only C++ facade (fm1cpc.hpp).
#include "fm1cpc.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace fm1cpc {

// ----------------------------------------------------------------------------------- YM2149State

YM2149State::YM2149State() { Reset(); }

void YM2149State::Reset()
{
    ymstate_reset(&st_);
    frames_.clear();
}

void YM2149State::SetTone(int ch, std::uint32_t period) { ymstate_tone(&st_, ch, period); }
void YM2149State::SetNoise(std::uint32_t period) { ymstate_noise(&st_, period); }
void YM2149State::SetMixer(int ch, bool tone, bool noise) { ymstate_mix(&st_, ch, tone, noise); }
void YM2149State::SetVolume(int ch, std::uint32_t v) { ymstate_volume(&st_, ch, v); }

void YM2149State::SetEnvelope(std::uint32_t period, std::uint32_t shape, bool retrig)
{
    ymstate_env_period(&st_, period);
    ymstate_env_shape(&st_, shape, retrig);
}

std::uint16_t YM2149State::Tone(int ch) const
{
    return ch >= 0 && ch < kChannels ? ymstate_tone_of(&st_, ch) : 0;
}

std::uint8_t YM2149State::Volume(int ch) const
{
    return ch >= 0 && ch < kChannels ? ymstate_volume_of(&st_, ch) : 0;
}

std::uint8_t YM2149State::Noise() const { return st_.reg[6]; }

std::uint16_t YM2149State::EnvelopePeriod() const
{
    return static_cast<std::uint16_t>(st_.reg[11] | (st_.reg[12] << 8));
}

bool YM2149State::EnvelopeWritten() const { return st_.r13w != 0; }

YM2149State::Frame YM2149State::Registers() const
{
    Frame f;
    std::copy(st_.reg, st_.reg + 16, f.begin());
    f[14] = f[15] = 0;
    return f;
}

YM2149State::Frame YM2149State::ToFrame() const
{
    Frame f;
    ymstate_frame(&st_, f.data());
    return f;
}

void YM2149State::Commit()
{
    frames_.push_back(ToFrame());
    ymstate_end_frame(&st_);
}

// ----------------------------------------------------------------------------------------- Song

namespace {

struct Reader {
    const std::uint8_t* p;
    std::size_t n, i;
};

int GetByte(void* c)
{
    Reader* r = static_cast<Reader*>(c);
    return r->i < r->n ? r->p[r->i++] : -1;
}

void PutBytes(void* c, const std::uint8_t* b, std::uint32_t n)
{
    std::vector<std::uint8_t>* v = static_cast<std::vector<std::uint8_t>*>(c);
    v->insert(v->end(), b, b + n);
}

std::string Field(const char* s, std::size_t size)
{
    const void* end = std::memchr(s, 0, size);
    return std::string(s, end ? static_cast<const char*>(end) : s + size);
}

void SetField(char* dst, std::size_t size, const std::string& s)
{
    std::memset(dst, 0, size);
    std::memcpy(dst, s.data(), std::min(s.size(), size - 1));
}

}  // namespace

Song::Song() : p_(new song_t) { song_init(p_.get()); }

Song::Song(const Song& o) : p_(new song_t(*o.p_)) {}

Song& Song::operator=(const Song& o)
{
    if (this != &o)
        *p_ = *o.p_;
    return *this;
}

void Song::Init() { song_init(p_.get()); }

bool Song::Load(const std::uint8_t* data, std::size_t size)
{
    if (!data && size)
        return false;
    std::unique_ptr<song_t> tmp(new song_t);
    Reader r = {data, size, 0};
    if (song_read(tmp.get(), GetByte, &r) != 0)
        return false;
    p_.swap(tmp);
    return true;
}

std::vector<std::uint8_t> Song::Save() const
{
    std::vector<std::uint8_t> out;
    song_write(p_.get(), PutBytes, &out);
    return out;
}

std::string Song::Name() const { return Field(p_->title, sizeof(p_->title)); }
std::string Song::Author() const { return Field(p_->author, sizeof(p_->author)); }
std::string Song::Comment() const { return Field(p_->comment, sizeof(p_->comment)); }
void Song::SetName(const std::string& s) { SetField(p_->title, sizeof(p_->title), s); }
void Song::SetAuthor(const std::string& s) { SetField(p_->author, sizeof(p_->author), s); }
void Song::SetComment(const std::string& s) { SetField(p_->comment, sizeof(p_->comment), s); }

bool Song::SetTempo(int hz)
{
    if (hz < 1 || hz > 300)
        return false;
    p_->tempo = static_cast<std::uint16_t>(hz);
    return true;
}

bool Song::SetSpeed(int ticks)
{
    if (ticks < 1 || ticks > 255)
        return false;
    p_->speed = static_cast<std::uint8_t>(ticks);
    return true;
}

bool Song::SetRows(int rows)
{
    if (rows < 1 || rows > MAX_ROWS)
        return false;
    return song_set_rows(p_.get(), rows) == 0;
}

bool Song::SetClock(int clk)
{
    if (clk < 0 || clk >= NCLK)
        return false;
    p_->clock = static_cast<std::uint8_t>(clk);
    return true;
}

std::uint32_t Song::ClockHz() const { return song_clock(p_.get()); }

// ----------------------------------------------------------------------------------------- YM6

namespace {

std::mutex g_export_lock;

// The core plays the global `song`: it holds the caller's own while the export runs.
class GlobalSong {
public:
    explicit GlobalSong(const song_t& s) : saved_(new song_t)
    {
        std::memcpy(saved_.get(), &::song, sizeof(song_t));
        std::memcpy(&::song, &s, sizeof(song_t));
    }
    ~GlobalSong() { std::memcpy(&::song, saved_.get(), sizeof(song_t)); }
    GlobalSong(const GlobalSong&) = delete;
    GlobalSong& operator=(const GlobalSong&) = delete;

private:
    std::unique_ptr<song_t> saved_;
};

int FileSink(void* ctx, const std::uint8_t* d, std::uint32_t n)
{
    return std::fwrite(d, 1, n, static_cast<std::FILE*>(ctx)) == n ? 0 : 1;
}

int VectorSink(void* ctx, const std::uint8_t* d, std::uint32_t n)
{
    PutBytes(ctx, d, n);
    return 0;
}

int Run(const Song& from, const YM6Options& o, ym6_sink_fn sink, void* ctx, YM6Result* result)
{
    std::lock_guard<std::mutex> lock(g_export_lock);
    GlobalSong global(from.Raw());
    ym6_opts_t c;
    ym6_info_t info;
    std::vector<std::uint8_t> work;
    int rc;
    ym6_opts_default(&c);
    c.interleaved = o.interleaved ? 1 : 0;
    c.extra_loops = o.extra_loops;
    c.max_frames = o.max_frames;
    c.name = o.name ? o.name->c_str() : nullptr;
    c.author = o.author ? o.author->c_str() : nullptr;
    c.comment = o.comment ? o.comment->c_str() : nullptr;
    std::memset(&info, 0, sizeof(info));
    rc = ym6_measure(&c, &info);
    if (rc == YM6_OK && o.interleaved && info.frames <= (64u << 20) / 14) {
        // on the host the scratch buffer is cheap: all the registers in one pass instead of fourteen
        work.resize(static_cast<std::size_t>(info.frames) * 14);
        c.work = work.data();
        c.work_size = static_cast<std::uint32_t>(work.size());
    }
    if (rc == YM6_OK)
        rc = ym6_export(sink, ctx, &c, &info);
    if (result) {
        result->status = rc;
        result->frames = info.frames;
        result->loop_frame = info.loop_frame;
        result->bytes = info.bytes;
        result->clock = info.clock;
        result->rate = info.rate;
    }
    return rc;
}

}  // namespace

bool ExportYM6(const Song& s, const char* filename, const YM6Options& opts, YM6Result* result)
{
    YM6Result local;
    YM6Result& r = result ? *result : local;
    r = YM6Result();
    if (!filename || !*filename) {
        r.status = YM6_E_ARG;
        return false;
    }
    std::FILE* f = std::fopen(filename, "wb");
    if (!f) {
        r.status = YM6_E_SINK;
        return false;
    }
    bool ok = Run(s, opts, FileSink, f, &r) == YM6_OK;
    if (std::fclose(f) != 0 && ok) {
        ok = false;
        r.status = YM6_E_SINK;
    }
    if (!ok)
        std::remove(filename);
    return ok;
}

std::vector<std::uint8_t> ExportYM6(const Song& s, const YM6Options& opts, YM6Result* result)
{
    std::vector<std::uint8_t> out;
    if (Run(s, opts, VectorSink, &out, result) != YM6_OK)
        out.clear();
    return out;
}

std::vector<std::uint8_t> ExportYM6(const Song& s) { return ExportYM6(s, YM6Options(), nullptr); }

}  // namespace fm1cpc
