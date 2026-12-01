#pragma once
// model/Media.hpp -- what a video file IS, and what Vidpump thinks of it.
// GTK-free (the two-layer seam): the UI hands in ffprobe's JSON as a string and
// gets back plain structs, so the selftest drives every case headless.
//
//   ffprobe -v error -print_format json -show_format -show_streams FILE
//        -> parse_probe()  -> MediaInfo     (the facts)
//        -> assess()       -> Assessment    (the verdict: ready / audio only /
//                                            convert / skip, and why)
//
// The verdict's one rule: Jellyfin in a browser direct-plays H.264 (8-bit) +
// AAC. Anything else makes the Pi transcode. 4K and HDR are skipped on
// purpose -- H.264 is the wrong home for them (keep those as HEVC).

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vidpump::model {

struct VideoStream {
    int         index = -1;          // the stream's index in the file (for -map 0:N)
    std::string codec;               // ffprobe codec_name: "hevc", "h264", ...
    std::string profile;             // "Main 10", "High", ...
    std::string pix_fmt;             // "yuv420p10le", ...
    int         width = 0, height = 0;
    int         bit_depth = 8;
    std::string hdr;                 // "" / "HDR10" / "HLG" / "Dolby Vision"
    double      fps = 0;
    bool        cover_art = false;   // an attached picture, not the movie
};

struct AudioStream {
    int         index = -1;
    std::string codec;               // "aac", "dts", "truehd", "eac3", ...
    std::string profile;             // "DTS-HD MA", "LC", ...
    int         channels = 0;
    std::string lang;                // tags.language, "" when untagged
    std::string title;               // tags.title
};

struct SubStream {
    int         index = -1;
    std::string codec;               // "subrip", "ass", "hdmv_pgs_subtitle", ...
    std::string lang;
    std::string title;
    bool        image = false;       // PGS / DVD / DVB: bitmaps, not text
    bool        forced = false;
};

struct MediaInfo {
    std::string  container;          // format_name's first entry: "matroska", "mov", ...
    std::string  container_long;     // format_long_name
    double       duration = 0;       // seconds (0 = unknown)
    std::int64_t size = 0;           // bytes (format.size)
    std::int64_t bitrate = 0;        // bits/s (format.bit_rate)
    std::vector<VideoStream> video;  // cover art included, flagged
    std::vector<AudioStream> audio;
    std::vector<SubStream>   subs;
    int          attachments = 0;    // fonts and the like (MKV)

    // The movie: the first video stream that is not cover art.
    const VideoStream* main_video() const;
};

// nullopt + *err on JSON that isn't ffprobe's shape.
std::optional<MediaInfo> parse_probe(std::string_view json, std::string* err = nullptr);

enum class Verdict {
    Ready,       // already H.264 8-bit + AAC: nothing to do
    AudioOnly,   // H.264 8-bit video stays; only the audio becomes AAC (fast)
    Convert,     // the video is re-encoded to H.264 (the slow one)
    Skip,        // 4K / HDR / no video: Vidpump leaves it alone
};

const char* verdict_name(Verdict v);   // "ready" / "audio-only" / "convert" / "skip"

struct Assessment {
    Verdict                  verdict = Verdict::Skip;
    std::string              headline;   // one line for the page
    std::vector<std::string> notes;      // why, and anything worth knowing
};

Assessment assess(const MediaInfo& m);

// ── words for the cards ─────────────────────────────────────────────────────
std::string codec_label(std::string_view codec);   // "hevc" -> "HEVC", "hdmv_pgs_subtitle" -> "PGS"
std::string channels_label(int ch);                // 2 -> "stereo", 6 -> "5.1", 8 -> "7.1"
std::string format_duration(double seconds);       // 6730.4 -> "1:52:10"; 95 -> "1:35"
std::string format_size(std::int64_t bytes);       // "4.2 GB", "880 MB"
std::string format_fps(double fps);                // 23.976 -> "23.976", 25 -> "25"

}  // namespace vidpump::model
