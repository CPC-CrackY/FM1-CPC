// SPDX-License-Identifier: GPL-3.0-only
// FM1-CPC-Tracker: a C++17 facade over the C core, for the HOST only (tools, tests, the AT3 compat layer).
// It is not part of the firmware: the device build never sees it (tools/build.py compiles explicit lists of
// .c files, and the .hpp / .cpp here are not among them).
//
//   YM2149State   the register state the player builds (ymstate.h) with a list of frames to export
//   Song          a song_t kept on the heap (it is about 150 KB), loaded and saved as the "FM1C" stream
//   ExportYM6     a Song to a YM6 file or to memory, through the C core (ym6.h)
//
// The C core plays through global state (the player and `song`), so ExportYM6 is NOT thread-safe: calls to it
// are serialised among themselves, but nothing else may use the player or `song` at the same time. The
// program that links fm1cpc.cpp must define the global `song_t song;`, as every user of the player core does.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

extern "C" {
#include "song.h"
#include "ymstate.h"
#include "ym6.h"
}

namespace fm1cpc {

// ----------------------------------------------------------------------------------- YM2149State
// The registers of the chip as a player routine would write them, frame after frame. Out-of-range channels are
// ignored, and the values are cut to their register's width, as in the C core.
class YM2149State {
public:
    using Frame = std::array<std::uint8_t, 16>;      // R0..R15 of a YM file (R14, R15 are 0)

    static constexpr int kChannels = 3;

    YM2149State();

    // All registers 0, the mixer 0x3F (every tone and noise off), no frames kept.
    void Reset();

    void SetTone(int ch, std::uint32_t period);                 // 12 bits
    void SetNoise(std::uint32_t period);                        // 5 bits
    void SetMixer(int ch, bool tone, bool noise);               // the channel's tone / noise open
    void SetVolume(int ch, std::uint32_t v);                    // 0..15; more: the hardware envelope (bit 4)
    void SetEnvelope(std::uint32_t period, std::uint32_t shape, bool retrig);   // R11/R12, R13; retrig: R13 is written this frame

    std::uint16_t Tone(int ch) const;
    std::uint8_t Volume(int ch) const;                          // R8..R10
    std::uint8_t Noise() const;
    std::uint16_t EnvelopePeriod() const;
    bool EnvelopeWritten() const;                               // R13 is written in this frame

    // R0..R13 as the chip holds them (R13: the last shape set, written or not); R14, R15 are 0.
    Frame Registers() const;
    // The frame as a YM file keeps it: R13 is 0xFF unless it is written in this frame.
    Frame ToFrame() const;

    // Takes ToFrame() into the list and starts the next frame (R13 not written).
    void Commit();
    const std::vector<Frame>& Frames() const { return frames_; }
    void ClearFrames() { frames_.clear(); }

private:
    ymstate_t st_;
    std::vector<Frame> frames_;
};

// ----------------------------------------------------------------------------------------- Song
// A song by value on the heap. Copying copies everything; there are no move operations (a moved-from song
// would have no storage), a copy is made instead.
class Song {
public:
    Song();
    Song(const Song& o);
    Song& operator=(const Song& o);
    void Swap(Song& o) noexcept { p_.swap(o.p_); }

    void Init();                                                // a new song (song_init)

    // The "FM1C" stream. Load reads one song from the front of the data (bytes after it are ignored); the
    // song is untouched when it returns false.
    bool Load(const std::uint8_t* data, std::size_t size);
    bool Load(const std::vector<std::uint8_t>& v) { return Load(v.data(), v.size()); }
    std::vector<std::uint8_t> Save() const;

    song_t& Raw() { return *p_; }
    const song_t& Raw() const { return *p_; }

    // The strings are cut to their size in the model (title and author 31 characters, comment 63).
    std::string Name() const;
    std::string Author() const;
    std::string Comment() const;
    void SetName(const std::string& s);
    void SetAuthor(const std::string& s);
    void SetComment(const std::string& s);

    // The setters say false, changing nothing, for a value outside the model's range.
    int Tempo() const { return p_->tempo; }                     // the replay frequency in Hz, 1..300
    bool SetTempo(int hz);
    int Speed() const { return p_->speed; }                     // ticks per row at the start, 1..255
    bool SetSpeed(int ticks);
    int Rows() const { return p_->rows; }                       // rows per pattern, 1..MAX_ROWS (tracks cut or extended)
    bool SetRows(int rows);
    int Clock() const { return p_->clock; }                     // CLK_CPC, CLK_ZX, CLK_ST, CLK_MSX, CLK_PENTAGON
    bool SetClock(int clk);
    std::uint32_t ClockHz() const;                              // the PSG's master clock in Hz
    int Positions() const { return p_->nord; }
    int LoopPosition() const { return p_->loop; }

private:
    std::unique_ptr<song_t> p_;
};

// ----------------------------------------------------------------------------------------- YM6
struct YM6Options {
    bool interleaved = true;                                    // register after register (what AT3 writes)
    std::uint16_t extra_loops = 0;                              // times the loop part is played again
    std::uint32_t max_frames = 0;                               // an error beyond this; 0: YM6_MAX_FRAMES
    std::optional<std::string> name, author, comment;           // by default the song's own
};

struct YM6Result {
    int status = 0;                                             // YM6_OK or a YM6_E_* code of ym6.h
    std::uint32_t frames = 0, loop_frame = 0, bytes = 0;
    std::uint32_t clock = 0;
    int rate = 0;
};

// The song to a YM6 file. False on any error (a file that cannot be created or written is YM6_E_SINK, a song
// longer than max_frames YM6_E_TOO_LONG); the partial file is then removed. `result`, when given, tells how
// far it went. While it runs the global `song` holds the given song, and has the caller's own again after.
bool ExportYM6(const Song& s, const char* filename, const YM6Options& opts = YM6Options(),
               YM6Result* result = nullptr);
// The same in memory; empty on error.
std::vector<std::uint8_t> ExportYM6(const Song& s, const YM6Options& opts, YM6Result* result = nullptr);
std::vector<std::uint8_t> ExportYM6(const Song& s);

}  // namespace fm1cpc
