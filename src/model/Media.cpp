#include "model/Media.hpp"

#include <json.hpp>

#include <cmath>
#include <cstdio>
#include <map>

// model/Media.cpp -- ffprobe's JSON -> MediaInfo -> a verdict. No GTK.

namespace vidpump::model {

using nlohmann::json;

namespace {

std::string str(const json& o, const char* key) {
    auto it = o.find(key);
    if (it == o.end() || it->is_null()) return {};
    if (it->is_string()) return it->get<std::string>();
    if (it->is_number_integer()) return std::to_string(it->get<long long>());
    if (it->is_number()) return std::to_string(it->get<double>());
    return {};
}

std::string tag(const json& s, const char* key) {
    auto it = s.find("tags");
    if (it == s.end() || !it->is_object()) return {};
    // Matroska tags arrive as "language"; some muxers write "LANGUAGE".
    std::string v = str(*it, key);
    if (v.empty()) {
        std::string up(key);
        for (auto& c : up) c = char(std::toupper((unsigned char)c));
        v = str(*it, up.c_str());
    }
    return v;
}

int flag(const json& s, const char* key) {
    auto it = s.find("disposition");
    if (it == s.end() || !it->is_object()) return 0;
    auto f = it->find(key);
    return (f != it->end() && f->is_number_integer()) ? f->get<int>() : 0;
}

double to_double(const std::string& s) {
    if (s.empty() || s == "N/A") return 0;
    try { return std::stod(s); } catch (...) { return 0; }
}

std::int64_t to_int(const std::string& s) {
    if (s.empty() || s == "N/A") return 0;
    try { return std::stoll(s); } catch (...) { return 0; }
}

// "24000/1001" -> 23.976...
double rate(const std::string& r) {
    auto slash = r.find('/');
    if (slash == std::string::npos) return to_double(r);
    const double n = to_double(r.substr(0, slash));
    const double d = to_double(r.substr(slash + 1));
    return d > 0 ? n / d : 0;
}

int depth_of(const std::string& pix_fmt, const std::string& raw_bits) {
    if (int b = int(to_int(raw_bits)); b > 0) return b;
    if (pix_fmt.find("12") != std::string::npos) return 12;
    if (pix_fmt.find("10") != std::string::npos) return 10;
    return 8;
}

bool is_image_sub(const std::string& codec) {
    return codec == "hdmv_pgs_subtitle" || codec == "dvd_subtitle" ||
           codec == "dvb_subtitle" || codec == "xsub";
}

std::string hdr_of(const json& s) {
    // Dolby Vision announces itself in side data; HDR10 / HLG by transfer.
    if (auto it = s.find("side_data_list"); it != s.end() && it->is_array())
        for (const auto& sd : *it)
            if (str(sd, "side_data_type").find("DOVI") != std::string::npos) return "Dolby Vision";
    const std::string t = str(s, "color_transfer");
    if (t == "smpte2084")    return "HDR10";
    if (t == "arib-std-b67") return "HLG";
    return {};
}

}  // namespace

const VideoStream* MediaInfo::main_video() const {
    for (const auto& v : video)
        if (!v.cover_art) return &v;
    return nullptr;
}

std::optional<MediaInfo> parse_probe(std::string_view text, std::string* err) {
    json j;
    try {
        j = json::parse(text);
    } catch (const std::exception& e) {
        if (err) *err = std::string("not JSON: ") + e.what();
        return std::nullopt;
    }
    if (!j.is_object() || !j.contains("format") || !j["format"].is_object()) {
        if (err) *err = "no \"format\" section -- not a media file ffprobe understood";
        return std::nullopt;
    }
    MediaInfo m;
    const json& f = j["format"];
    const std::string names = str(f, "format_name");
    m.container      = names.substr(0, names.find(','));
    m.container_long = str(f, "format_long_name");
    m.duration       = to_double(str(f, "duration"));
    m.size           = to_int(str(f, "size"));
    m.bitrate        = to_int(str(f, "bit_rate"));

    if (auto it = j.find("streams"); it != j.end() && it->is_array()) {
        for (const auto& s : *it) {
            const std::string type = str(s, "codec_type");
            const int index = int(to_int(str(s, "index")));
            if (type == "video") {
                VideoStream v;
                v.index     = index;
                v.codec     = str(s, "codec_name");
                v.profile   = str(s, "profile");
                v.pix_fmt   = str(s, "pix_fmt");
                v.width     = int(to_int(str(s, "width")));
                v.height    = int(to_int(str(s, "height")));
                v.bit_depth = depth_of(v.pix_fmt, str(s, "bits_per_raw_sample"));
                v.hdr       = hdr_of(s);
                v.fps       = rate(str(s, "avg_frame_rate"));
                if (v.fps <= 0) v.fps = rate(str(s, "r_frame_rate"));
                v.cover_art = flag(s, "attached_pic") != 0;
                m.video.push_back(std::move(v));
            } else if (type == "audio") {
                AudioStream a;
                a.index    = index;
                a.codec    = str(s, "codec_name");
                a.profile  = str(s, "profile");
                a.channels = int(to_int(str(s, "channels")));
                a.lang     = tag(s, "language");
                a.title    = tag(s, "title");
                m.audio.push_back(std::move(a));
            } else if (type == "subtitle") {
                SubStream t;
                t.index  = index;
                t.codec  = str(s, "codec_name");
                t.lang   = tag(s, "language");
                t.title  = tag(s, "title");
                t.image  = is_image_sub(t.codec);
                t.forced = flag(s, "forced") != 0;
                m.subs.push_back(std::move(t));
            } else if (type == "attachment") {
                ++m.attachments;
            }
        }
    }
    return m;
}

const char* verdict_name(Verdict v) {
    switch (v) {
        case Verdict::Ready:     return "ready";
        case Verdict::AudioOnly: return "audio-only";
        case Verdict::Convert:   return "convert";
        case Verdict::Skip:      return "skip";
    }
    return "skip";
}

Assessment assess(const MediaInfo& m) {
    Assessment a;
    const VideoStream* v = m.main_video();
    if (!v) {
        a.verdict  = Verdict::Skip;
        a.headline = "No video in this file.";
        return a;
    }
    const bool big = v->width > 2560 || v->height > 1600;
    if (big || !v->hdr.empty()) {
        a.verdict  = Verdict::Skip;
        a.headline = "Leave this one as HEVC.";
        if (big)            a.notes.push_back("It's 4K -- H.264 at that size is huge for no gain.");
        if (!v->hdr.empty()) a.notes.push_back(v->hdr + " would be lost: H.264 here is SDR.");
        a.notes.push_back("Play it in Jellyfin Media Player, which direct-plays HEVC.");
        return a;
    }

    const bool video_ok = v->codec == "h264" && v->bit_depth == 8;
    int non_aac = 0;
    for (const auto& au : m.audio)
        if (au.codec != "aac") ++non_aac;

    if (video_ok && non_aac == 0) {
        a.verdict  = Verdict::Ready;
        a.headline = "Already H.264 + AAC -- it direct-plays as it is.";
    } else if (video_ok) {
        a.verdict  = Verdict::AudioOnly;
        a.headline = "The video is fine; only the audio becomes AAC.";
        a.notes.push_back("Quick: the picture is copied, not re-encoded.");
    } else {
        a.verdict  = Verdict::Convert;
        a.headline = "Convert to H.264 + AAC.";
        if (v->codec == "h264")
            a.notes.push_back("10-bit H.264 is a format browsers can't play -- it goes to 8-bit.");
        else if (v->bit_depth > 8)
            a.notes.push_back(codec_label(v->codec) + " " + std::to_string(v->bit_depth) +
                              "-bit becomes 8-bit H.264.");
        if (non_aac == 0 && !m.audio.empty()) a.notes.push_back("The audio is AAC already: copied as is.");
    }
    if (a.verdict != Verdict::Ready && non_aac > 0)
        a.notes.push_back(std::to_string(non_aac) + (non_aac == 1 ? " audio track" : " audio tracks") +
                          " to AAC.");
    int image = 0;
    for (const auto& s : m.subs)
        if (s.image) ++image;
    if (image > 0)
        a.notes.push_back("Image subtitles (PGS) are kept, but a browser that shows them makes the "
                          "server burn them in.");
    if (m.audio.empty()) a.notes.push_back("No audio track.");
    return a;
}

std::string codec_label(std::string_view c) {
    static const std::map<std::string, std::string, std::less<>> names = {
        {"hevc", "HEVC"}, {"h264", "H.264"}, {"av1", "AV1"}, {"vp9", "VP9"}, {"vp8", "VP8"},
        {"mpeg4", "MPEG-4"}, {"mpeg2video", "MPEG-2"}, {"vc1", "VC-1"}, {"mjpeg", "JPEG"},
        {"aac", "AAC"}, {"ac3", "AC-3"}, {"eac3", "E-AC-3"}, {"dts", "DTS"}, {"truehd", "TrueHD"},
        {"flac", "FLAC"}, {"opus", "Opus"}, {"mp3", "MP3"}, {"vorbis", "Vorbis"},
        {"pcm_s16le", "PCM"}, {"pcm_s24le", "PCM"},
        {"subrip", "SRT"}, {"ass", "ASS"}, {"ssa", "SSA"}, {"webvtt", "WebVTT"},
        {"mov_text", "MP4 text"}, {"hdmv_pgs_subtitle", "PGS"}, {"dvd_subtitle", "VobSub"},
        {"dvb_subtitle", "DVB"},
    };
    if (auto it = names.find(c); it != names.end()) return it->second;
    std::string up(c);
    for (auto& ch : up) ch = char(std::toupper((unsigned char)ch));
    return up;
}

std::string channels_label(int ch) {
    switch (ch) {
        case 0:  return "";
        case 1:  return "mono";
        case 2:  return "stereo";
        case 6:  return "5.1";
        case 8:  return "7.1";
        default: return std::to_string(ch) + " ch";
    }
}

std::string format_duration(double s) {
    if (s <= 0) return "--";
    const long t = std::lround(s);
    const long h = t / 3600, mi = (t / 60) % 60, se = t % 60;
    char buf[32];
    if (h > 0) std::snprintf(buf, sizeof buf, "%ld:%02ld:%02ld", h, mi, se);
    else       std::snprintf(buf, sizeof buf, "%ld:%02ld", mi, se);
    return buf;
}

std::string format_size(std::int64_t b) {
    if (b <= 0) return "--";
    char buf[32];
    const double d = double(b);
    if (d >= 1e9)      std::snprintf(buf, sizeof buf, "%.1f GB", d / 1e9);
    else if (d >= 1e6) std::snprintf(buf, sizeof buf, "%.0f MB", d / 1e6);
    else if (d >= 1e3) std::snprintf(buf, sizeof buf, "%.0f KB", d / 1e3);
    else               std::snprintf(buf, sizeof buf, "%lld B", (long long)b);
    return buf;
}

std::string format_fps(double fps) {
    if (fps <= 0) return "";
    char buf[32];
    if (std::fabs(fps - std::round(fps)) < 0.005) std::snprintf(buf, sizeof buf, "%.0f", fps);
    else                                           std::snprintf(buf, sizeof buf, "%.3f", fps);
    return buf;
}

}  // namespace vidpump::model
