#include "model/Pump.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <sstream>

// model/Pump.cpp -- output naming, the ffmpeg command, progress. No GTK.

namespace vidpump::model {

namespace fs = std::filesystem;

Recipe recipe_from(const Settings& raw) {
    const Settings s = sanitized(raw);
    Recipe r;
    r.crf = s.crf;
    r.preset = s.preset;
    r.drop_image_subs = s.drop_image_subs;
    return r;
}

std::string replace_target(const std::string& input) {
    const fs::path in(input);
    return (in.parent_path() / (in.stem().string() + ".mkv")).string();
}

std::string output_path(const std::string& input,
                        const std::function<bool(const std::string&)>& exists,
                        const std::string& folder) {
    const fs::path in(input);
    const fs::path dir = folder.empty() ? in.parent_path() : fs::path(folder);
    const std::string stem = in.stem().string();
    for (int n = 1; n < 1000; ++n) {
        const std::string name =
            n == 1 ? stem + ".h264.mkv" : stem + ".h264 (" + std::to_string(n) + ").mkv";
        const std::string p = (dir / name).string();
        if (p == input) continue;
        if (!exists || !exists(p)) return p;
    }
    return (dir / (stem + ".h264.vidpump.mkv")).string();
}

std::string part_path(const std::string& output) { return output + ".part"; }

std::vector<std::string> ffprobe_args(const std::string& input) {
    return {"ffprobe", "-v", "error", "-print_format", "json",
            "-show_format", "-show_streams", input};
}

std::vector<std::string> ffmpeg_args(const std::string& input, const MediaInfo& m,
                                     const Assessment& a, const Recipe& r,
                                     const std::string& out) {
    std::vector<std::string> v = {
        "ffmpeg", "-hide_banner", "-nostdin", "-y",
        "-loglevel", "error", "-nostats", "-progress", "pipe:1",
        "-i", input,
    };
    const VideoStream* mv = m.main_video();
    // Map exactly what we keep: the movie (not cover art), every audio and
    // subtitle track, the attachments (ASS fonts). The '?' lets a file with
    // none of a kind through.
    if (mv) { v.push_back("-map"); v.push_back("0:" + std::to_string(mv->index)); }
    for (const auto& au : m.audio) { v.push_back("-map"); v.push_back("0:" + std::to_string(au.index)); }
    std::vector<const SubStream*> subs;   // the ones kept, in order
    for (const auto& s : m.subs)
        if (!(r.drop_image_subs && s.image)) subs.push_back(&s);
    for (const auto* s : subs) { v.push_back("-map"); v.push_back("0:" + std::to_string(s->index)); }
    if (m.attachments > 0) { v.push_back("-map"); v.push_back("0:t?"); }
    v.insert(v.end(), {"-map_metadata", "0", "-map_chapters", "0"});

    // Video.
    if (a.verdict == Verdict::AudioOnly || a.verdict == Verdict::Ready) {
        v.insert(v.end(), {"-c:v", "copy"});
    } else {
        v.insert(v.end(), {"-c:v", "libx264", "-preset", r.preset, "-crf", std::to_string(r.crf),
                           "-pix_fmt", "yuv420p", "-profile:v", "high", "-threads", "0"});
    }

    // Audio, track by track (output audio index = position in m.audio).
    for (std::size_t i = 0; i < m.audio.size(); ++i) {
        const auto& au = m.audio[i];
        const std::string sel = std::to_string(i);
        if (au.codec == "aac") {
            v.insert(v.end(), {"-c:a:" + sel, "copy"});
        } else {
            const int kbps = au.channels > 2 ? r.multi_kbps : r.stereo_kbps;
            v.insert(v.end(), {"-c:a:" + sel, "aac", "-b:a:" + sel, std::to_string(kbps) + "k"});
            // 7.1 from some sources arrives as an odd layout the AAC encoder
            // refuses; 6+ channels are held to their count, the layout is
            // ffmpeg's default for it.
            if (au.channels > 8) v.insert(v.end(), {"-ac:a:" + sel, "8"});
        }
    }

    // Subtitles: copied; MP4's text track becomes SRT (MKV can't hold mov_text).
    for (std::size_t i = 0; i < subs.size(); ++i) {
        const std::string sel = std::to_string(i);
        v.insert(v.end(), {"-c:s:" + sel, subs[i]->codec == "mov_text" ? "srt" : "copy"});
    }
    if (m.attachments > 0) v.insert(v.end(), {"-c:t", "copy"});

    // Sparse subtitle tracks can starve the muxer's queue on long films.
    v.insert(v.end(), {"-max_muxing_queue_size", "4096", "-f", "matroska", out});
    return v;
}

bool ProgressReader::feed(std::string_view line) {
    const auto eq = line.find('=');
    if (eq == std::string_view::npos) return false;
    const std::string key(line.substr(0, eq));
    std::string val(line.substr(eq + 1));
    while (!val.empty() && (val.back() == '\r' || val.back() == ' ')) val.pop_back();
    auto num = [](const std::string& s) -> double {
        if (s.empty() || s == "N/A") return -1;
        try { return std::stod(s); } catch (...) { return -1; }
    };
    if (key == "out_time_us" || key == "out_time_ms") {
        // Both are microseconds (out_time_ms is misnamed in ffmpeg).
        if (double us = num(val); us >= 0) m_next.out_time = us / 1e6;
    } else if (key == "speed") {
        if (!val.empty() && val.back() == 'x') val.pop_back();
        if (double s = num(val); s >= 0) m_next.speed = s;
    } else if (key == "fps") {
        if (double f = num(val); f >= 0) m_next.fps = f;
    } else if (key == "total_size") {
        if (double b = num(val); b >= 0) m_next.bytes = std::int64_t(b);
    } else if (key == "progress") {
        m_next.ended = (val == "end");
        m_now = m_next;
        return true;
    }
    return false;
}

double fraction(const Progress& p, double duration) {
    if (p.ended) return 1.0;
    if (duration <= 0) return 0.0;
    return std::clamp(p.out_time / duration, 0.0, 1.0);
}

double seconds_left(const Progress& p, double duration) {
    if (duration <= 0 || p.speed <= 0) return -1;
    const double remain = duration - p.out_time;
    return remain <= 0 ? 0 : remain / p.speed;
}

std::string left_label(double s) {
    if (s < 0) return "";
    const long t = std::lround(s);
    if (t < 60) return std::to_string(t) + " s left";
    const long mins = (t + 30) / 60;
    if (mins < 60) return std::to_string(mins) + " min left";
    return std::to_string(mins / 60) + " h " + std::to_string(mins % 60) + " min left";
}

bool has_encoder(std::string_view listing, std::string_view name) {
    // Lines look like " V....D libx264              libx264 H.264 / AVC ...":
    // flags, then the name as the second word.
    // The legend above the " ------" rule has the same shape (" V..... = Video"),
    // so only lines after the rule count. A listing with no rule: all count.
    const bool ruled = listing.find("\n ------") != std::string_view::npos;
    bool past_rule = !ruled;
    std::size_t at = 0;
    while (at < listing.size()) {
        std::size_t nl = listing.find('\n', at);
        if (nl == std::string_view::npos) nl = listing.size();
        std::istringstream ls{std::string(listing.substr(at, nl - at))};
        std::string flags, word;
        if (ls >> flags) {
            if (flags.find_first_not_of('-') == std::string::npos) past_rule = true;
            else if (past_rule && ls >> word && word == name && flags.size() == 6) return true;
        }
        at = nl + 1;
    }
    return false;
}

std::string tail_lines(std::string_view text, int n) {
    std::vector<std::string> lines;
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t nl = text.find('\n', at);
        if (nl == std::string_view::npos) nl = text.size();
        std::string l(text.substr(at, nl - at));
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        if (!l.empty()) lines.push_back(std::move(l));
        at = nl + 1;
    }
    std::string out;
    const int from = std::max(0, int(lines.size()) - n);
    for (int i = from; i < int(lines.size()); ++i) {
        if (!out.empty()) out += "\n";
        out += lines[std::size_t(i)];
    }
    return out;
}

}  // namespace vidpump::model
