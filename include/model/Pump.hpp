#pragma once
// model/Pump.hpp -- the GTK-free half of a conversion: which file to write,
// the ffmpeg command line, and reading ffmpeg's progress. The UI runs the
// process (src/Runner.cpp); everything it decides is here, so the selftest
// can check the command for every kind of input without running ffmpeg.
//
// The house recipe (Scott, s001):
//   video  H.264 (libx264), CRF 20, preset slow, 8-bit 4:2:0, all cores
//          -- or copied, when it is already 8-bit H.264
//   audio  AAC, every track kept (copied when it is AAC already)
//   subs   every track kept, copied (MP4 text -> SRT, which MKV can hold)
//   out    MKV next to the original: "Movie.mkv" -> "Movie.h264.mkv"
//          written as "Movie.h264.mkv.part" and renamed only on success

#include "model/Media.hpp"
#include "model/Settings.hpp"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace vidpump::model {

struct Recipe {
    int         crf    = 20;
    std::string preset = "slow";
    int         stereo_kbps = 192;   // AAC for 1-2 channels
    int         multi_kbps  = 384;   // AAC for 3+ channels (5.1, 7.1)
    bool        drop_image_subs = false;   // s003: leave PGS / VobSub / DVB out
};

// The recipe the settings ask for (s003).
Recipe recipe_from(const Settings& s);

// "dir/Movie.mkv" -> "dir/Movie.h264.mkv"; if that exists (exists() says so),
// "dir/Movie.h264 (2).mkv", "(3)", ... Never the input itself. With `folder`
// (s003, Place::Folder) the same names, in that folder instead.
std::string output_path(const std::string& input,
                        const std::function<bool(const std::string&)>& exists,
                        const std::string& folder = {});

// Replace-the-original (s003): the name the finished file takes once the
// original is in the Trash -- "dir/Movie.mkv" (an .mp4 becomes .mkv).
std::string replace_target(const std::string& input);

// Where ffmpeg writes until it finishes: output + ".part".
std::string part_path(const std::string& output);

// The whole argv, "ffmpeg" first. `out` is the .part path (the muxer is named
// with -f, so the extension doesn't matter).
std::vector<std::string> ffmpeg_args(const std::string& input, const MediaInfo& m,
                                     const Assessment& a, const Recipe& r,
                                     const std::string& out);

// ffprobe's argv for a file (JSON out).
std::vector<std::string> ffprobe_args(const std::string& input);

// ── ffmpeg -progress pipe:1 ─────────────────────────────────────────────────
// ffmpeg writes key=value lines, a block at a time, each block ending in
// "progress=continue" (or "progress=end" on the last).
struct Progress {
    double       out_time = 0;   // seconds of output written
    double       speed    = 0;   // 1.9 = 1.9x real time (0 = not known yet)
    double       fps      = 0;
    std::int64_t bytes    = 0;   // total_size
    bool         ended    = false;
};

class ProgressReader {
public:
    // Feed one line (no newline). True when it closed a block -- repaint then.
    bool feed(std::string_view line);
    const Progress& now() const { return m_now; }

private:
    Progress m_now;
    Progress m_next;
};

// 0..1 against the input's duration (0 when the duration is unknown).
double fraction(const Progress& p, double duration);

// Seconds left at the current speed; < 0 when not known yet.
double seconds_left(const Progress& p, double duration);

// "14 min left", "45 s left", "1 h 12 min left", "" when unknown.
std::string left_label(double seconds);

// ── the encoders ffmpeg has ─────────────────────────────────────────────────
// `ffmpeg -hide_banner -encoders` -> is this one listed? (Fedora's stock
// ffmpeg-free has no libx264; RPM Fusion's ffmpeg does.)
bool has_encoder(std::string_view listing, std::string_view name);

// The last `n` non-empty lines of ffmpeg's stderr, for a failure card.
std::string tail_lines(std::string_view text, int n);

}  // namespace vidpump::model
