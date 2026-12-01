// vidpump_selftest -- the headless model harness. No display, no ffmpeg: every
// decision Vidpump makes about a file is checked here from ffprobe-shaped JSON.
//
//   ./build/vidpump_selftest

#include "model/Look.hpp"
#include "model/Media.hpp"
#include "model/Pump.hpp"
#include "model/Queue.hpp"
#include "model/Settings.hpp"
#include "model/Shortcuts.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace model = vidpump::model;

namespace {
int g_pass = 0, g_fail = 0;
void check(const std::string& name, bool ok, const std::string& detail = "") {
    if (ok) { ++g_pass; std::cout << "  PASS  " << name; }
    else    { ++g_fail; std::cout << "  FAIL  " << name; }
    if (!detail.empty()) std::cout << "  (" << detail << ")";
    std::cout << "\n";
}

bool has(const std::vector<std::string>& v, const std::string& s) {
    return std::find(v.begin(), v.end(), s) != v.end();
}
// "-c:a:0" followed by "aac"?
bool pair_of(const std::vector<std::string>& v, const std::string& k, const std::string& val) {
    for (std::size_t i = 0; i + 1 < v.size(); ++i)
        if (v[i] == k && v[i + 1] == val) return true;
    return false;
}
std::string join(const std::vector<std::string>& v) {
    std::string o;
    for (const auto& s : v) { if (!o.empty()) o += ' '; o += s; }
    return o;
}

// ── fixtures: trimmed ffprobe output ─────────────────────────────────────────
// A 1080p 10-bit HEVC MKV: cover art, DTS 5.1 + AAC stereo commentary, PGS +
// SRT subs, a font attachment.
const char* kHevc = R"({
 "streams": [
  {"index":0,"codec_name":"hevc","codec_type":"video","profile":"Main 10","width":1920,"height":1080,
   "pix_fmt":"yuv420p10le","avg_frame_rate":"24000/1001","r_frame_rate":"24000/1001",
   "color_transfer":"bt709","disposition":{"attached_pic":0}},
  {"index":1,"codec_name":"dts","codec_type":"audio","profile":"DTS-HD MA","channels":6,
   "tags":{"language":"eng","title":"Main"}},
  {"index":2,"codec_name":"aac","codec_type":"audio","channels":2,"tags":{"language":"eng","title":"Commentary"}},
  {"index":3,"codec_name":"hdmv_pgs_subtitle","codec_type":"subtitle","tags":{"language":"eng"},
   "disposition":{"forced":1}},
  {"index":4,"codec_name":"subrip","codec_type":"subtitle","tags":{"LANGUAGE":"spa"}},
  {"index":5,"codec_name":"ttf","codec_type":"attachment"},
  {"index":6,"codec_name":"mjpeg","codec_type":"video","width":600,"height":900,
   "disposition":{"attached_pic":1}}
 ],
 "format": {"format_name":"matroska,webm","format_long_name":"Matroska / WebM",
            "duration":"6730.400000","size":"4200000000","bit_rate":"4992000"}
})";

// 8-bit H.264 + AC-3: only the audio needs work.
const char* kH264Ac3 = R"({
 "streams": [
  {"index":0,"codec_name":"h264","codec_type":"video","profile":"High","width":1280,"height":720,
   "pix_fmt":"yuv420p","avg_frame_rate":"25/1"},
  {"index":1,"codec_name":"ac3","codec_type":"audio","channels":6}
 ],
 "format": {"format_name":"matroska,webm","duration":"1500.0","size":"900000000"}
})";

// Already right.
const char* kReady = R"({
 "streams": [
  {"index":0,"codec_name":"h264","codec_type":"video","width":1920,"height":1080,"pix_fmt":"yuv420p",
   "avg_frame_rate":"30000/1001"},
  {"index":1,"codec_name":"aac","codec_type":"audio","channels":2}
 ],
 "format": {"format_name":"matroska,webm","duration":"60","size":"50000000"}
})";

// 4K HDR10 HEVC.
const char* k4kHdr = R"({
 "streams": [
  {"index":0,"codec_name":"hevc","codec_type":"video","width":3840,"height":2160,"pix_fmt":"yuv420p10le",
   "color_transfer":"smpte2084","avg_frame_rate":"24000/1001"},
  {"index":1,"codec_name":"truehd","codec_type":"audio","channels":8}
 ],
 "format": {"format_name":"matroska,webm","duration":"7000","size":"60000000000"}
})";

// An MP4 with a mov_text track and 10-bit H.264 (Hi10P).
const char* kMp4Hi10 = R"({
 "streams": [
  {"index":0,"codec_name":"h264","codec_type":"video","profile":"High 10","width":1920,"height":1080,
   "pix_fmt":"yuv420p10le","avg_frame_rate":"24/1"},
  {"index":1,"codec_name":"aac","codec_type":"audio","channels":2},
  {"index":2,"codec_name":"mov_text","codec_type":"subtitle","tags":{"language":"eng"}}
 ],
 "format": {"format_name":"mov,mp4,m4a,3gp,3g2,mj2","duration":"100","size":"1000"}
})";

std::string read_file(const std::string& p) {
    std::ifstream f(p);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}
}  // namespace

int main() {
    std::cout << "vidpump selftest\n-----------------------------------------------\n";

    // ── parse ────────────────────────────────────────────────────────────────
    {
        std::string err;
        auto m = model::parse_probe(kHevc, &err);
        check("parse: the HEVC fixture parses", m.has_value(), err);
        if (m) {
            check("parse: container is the first name", m->container == "matroska", m->container);
            check("parse: duration", m->duration > 6730 && m->duration < 6731);
            check("parse: size", m->size == 4200000000LL);
            check("parse: two video streams, one is cover art",
                  m->video.size() == 2 && m->video[1].cover_art);
            const auto* v = m->main_video();
            check("parse: main video is the movie", v && v->index == 0);
            check("parse: 10-bit from pix_fmt", v && v->bit_depth == 10);
            check("parse: fps 23.976", v && model::format_fps(v->fps) == "23.976",
                  v ? model::format_fps(v->fps) : "");
            check("parse: no HDR on bt709", v && v->hdr.empty());
            check("parse: audio tracks", m->audio.size() == 2 && m->audio[0].channels == 6);
            check("parse: audio language + title", m->audio[1].lang == "eng" && m->audio[1].title == "Commentary");
            check("parse: PGS is an image sub, forced", m->subs.size() == 2 && m->subs[0].image && m->subs[0].forced);
            check("parse: SRT is text; LANGUAGE tag in caps read", !m->subs[1].image && m->subs[1].lang == "spa",
                  m->subs[1].lang);
            check("parse: one attachment", m->attachments == 1);
        }
        check("parse: garbage refused", !model::parse_probe("not json", &err) && !err.empty());
        check("parse: JSON without format refused", !model::parse_probe("{\"streams\":[]}", &err));
        auto h = model::parse_probe(k4kHdr);
        check("parse: HDR10 from smpte2084", h && h->main_video() && h->main_video()->hdr == "HDR10");
        auto dv = model::parse_probe(R"({"streams":[{"index":0,"codec_type":"video","codec_name":"hevc",
            "width":1920,"height":1080,"side_data_list":[{"side_data_type":"DOVI configuration record"}]}],
            "format":{"format_name":"matroska"}})");
        check("parse: Dolby Vision from side data", dv && dv->main_video() && dv->main_video()->hdr == "Dolby Vision");
    }

    // ── assess ───────────────────────────────────────────────────────────────
    {
        auto verdict = [](const char* j) { return model::assess(*model::parse_probe(j)).verdict; };
        check("assess: HEVC 1080p -> convert", verdict(kHevc) == model::Verdict::Convert);
        check("assess: H.264 + AC-3 -> audio only", verdict(kH264Ac3) == model::Verdict::AudioOnly);
        check("assess: H.264 + AAC -> ready", verdict(kReady) == model::Verdict::Ready);
        check("assess: 4K HDR -> skip", verdict(k4kHdr) == model::Verdict::Skip);
        check("assess: 10-bit H.264 -> convert", verdict(kMp4Hi10) == model::Verdict::Convert);
        auto noaud = model::parse_probe(R"({"streams":[{"index":0,"codec_type":"audio","codec_name":"mp3"}],
            "format":{"format_name":"mp3"}})");
        check("assess: no video -> skip", noaud && model::assess(*noaud).verdict == model::Verdict::Skip);
        const auto a = model::assess(*model::parse_probe(kHevc));
        bool pgs_note = false;
        for (const auto& n : a.notes) if (n.find("PGS") != std::string::npos) pgs_note = true;
        check("assess: PGS gets a note", pgs_note);
        const auto k = model::assess(*model::parse_probe(k4kHdr));
        check("assess: 4K HDR says why (both)", k.notes.size() >= 2);
    }

    // ── the ffmpeg command ───────────────────────────────────────────────────
    {
        const model::Recipe r;
        {
            auto m = *model::parse_probe(kHevc);
            auto a = model::assess(m);
            auto v = model::ffmpeg_args("/v/Movie.mkv", m, a, r, "/v/Movie.h264.mkv.part");
            const std::string s = join(v);
            check("args: ffmpeg first, input given", v.front() == "ffmpeg" && pair_of(v, "-i", "/v/Movie.mkv"));
            check("args: progress on stdout", pair_of(v, "-progress", "pipe:1") && has(v, "-nostdin"));
            check("args: the movie mapped, cover art not",
                  pair_of(v, "-map", "0:0") && !pair_of(v, "-map", "0:6"), s);
            check("args: every audio + sub mapped",
                  pair_of(v, "-map", "0:1") && pair_of(v, "-map", "0:2") &&
                  pair_of(v, "-map", "0:3") && pair_of(v, "-map", "0:4"));
            check("args: attachments mapped + copied", pair_of(v, "-map", "0:t?") && pair_of(v, "-c:t", "copy"));
            check("args: libx264 CRF 20 slow 8-bit",
                  pair_of(v, "-c:v", "libx264") && pair_of(v, "-crf", "20") &&
                  pair_of(v, "-preset", "slow") && pair_of(v, "-pix_fmt", "yuv420p"));
            check("args: all cores", pair_of(v, "-threads", "0"));
            check("args: DTS 5.1 -> AAC 384k", pair_of(v, "-c:a:0", "aac") && pair_of(v, "-b:a:0", "384k"));
            check("args: AAC commentary copied", pair_of(v, "-c:a:1", "copy"));
            check("args: subs copied", pair_of(v, "-c:s:0", "copy") && pair_of(v, "-c:s:1", "copy"));
            check("args: matroska to the .part", pair_of(v, "-f", "matroska") && v.back() == "/v/Movie.h264.mkv.part");
        }
        {
            auto m = *model::parse_probe(kH264Ac3);
            auto v = model::ffmpeg_args("in.mkv", m, model::assess(m), r, "out.part");
            check("args: audio-only copies the video", pair_of(v, "-c:v", "copy") && !has(v, "libx264"));
            check("args: AC-3 5.1 -> AAC", pair_of(v, "-c:a:0", "aac"));
        }
        {
            auto m = *model::parse_probe(kMp4Hi10);
            auto v = model::ffmpeg_args("in.mp4", m, model::assess(m), r, "out.part");
            check("args: mov_text -> srt", pair_of(v, "-c:s:0", "srt"));
            check("args: no attachments, no 0:t map", !pair_of(v, "-map", "0:t?"));
        }
        const auto p = model::ffprobe_args("/x/a b.mkv");
        check("probe args: JSON, the file last", p.front() == "ffprobe" && p.back() == "/x/a b.mkv" && has(p, "json"));
    }

    // ── output naming ────────────────────────────────────────────────────────
    {
        std::set<std::string> disk;
        auto exists = [&](const std::string& s) { return disk.count(s) > 0; };
        check("name: Movie.mkv -> Movie.h264.mkv",
              model::output_path("/v/Movie.mkv", exists) == "/v/Movie.h264.mkv");
        disk.insert("/v/Movie.h264.mkv");
        check("name: taken -> (2)", model::output_path("/v/Movie.mkv", exists) == "/v/Movie.h264 (2).mkv");
        disk.insert("/v/Movie.h264 (2).mkv");
        check("name: (2) taken -> (3)", model::output_path("/v/Movie.mkv", exists) == "/v/Movie.h264 (3).mkv");
        check("name: an .mp4 becomes .h264.mkv", model::output_path("/v/Clip.mp4", exists) == "/v/Clip.h264.mkv");
        check("name: dots in the name kept",
              model::output_path("/v/The.Film.2001.mkv", exists) == "/v/The.Film.2001.h264.mkv");
        check("name: .part", model::part_path("/v/a.h264.mkv") == "/v/a.h264.mkv.part");
    }

    // ── progress ─────────────────────────────────────────────────────────────
    {
        model::ProgressReader pr;
        bool closed = false;
        for (const char* l : {"frame=120", "fps=48.5", "total_size=1048576", "out_time_us=5000000",
                              "out_time_ms=5000000", "out_time=00:00:05.000000", "speed=2.03x"})
            closed |= pr.feed(l);
        check("progress: nothing until the block closes", !closed && pr.now().out_time == 0);
        check("progress: block closes on progress=", pr.feed("progress=continue"));
        const auto& n = pr.now();
        check("progress: out_time 5 s", n.out_time == 5.0);
        check("progress: speed 2.03", n.speed > 2.02 && n.speed < 2.04);
        check("progress: fps + size", n.fps == 48.5 && n.bytes == 1048576);
        check("progress: fraction 5/100", std::abs(model::fraction(n, 100) - 0.05) < 1e-9);
        check("progress: 95 s at 2.03x ~ 47 s left", std::abs(model::seconds_left(n, 100) - 95 / 2.03) < 1e-6);
        pr.feed("out_time_us=N/A");
        pr.feed("speed=N/A");
        pr.feed("progress=continue");
        check("progress: N/A keeps the last good values", pr.now().out_time == 5.0 && pr.now().speed > 2);
        pr.feed("progress=end");
        check("progress: end -> 100%", pr.now().ended && model::fraction(pr.now(), 100) == 1.0);
        check("progress: unknown duration -> 0", model::fraction(model::Progress{}, 0) == 0.0);
        check("left: 45 s", model::left_label(45) == "45 s left", model::left_label(45));
        check("left: 14 min", model::left_label(14 * 60 + 10) == "14 min left", model::left_label(850));
        check("left: 1 h 12 min", model::left_label(72 * 60) == "1 h 12 min left", model::left_label(4320));
        check("left: unknown is blank", model::left_label(-1).empty());
    }

    // ── encoders, labels ─────────────────────────────────────────────────────
    {
        const char* listing =
            "Encoders:\n V..... = Video\n ------\n"
            " V....D libx264rgb           libx264 H.264 RGB\n"
            " V....D libopenh264          OpenH264\n"
            " A....D aac                  AAC (Advanced Audio Coding)\n";
        check("encoders: aac found", model::has_encoder(listing, "aac"));
        check("encoders: libx264rgb is not libx264", !model::has_encoder(listing, "libx264"));
        check("encoders: the legend line is not an encoder", !model::has_encoder(listing, "="));
        check("labels: codecs", model::codec_label("hevc") == "HEVC" &&
                                model::codec_label("hdmv_pgs_subtitle") == "PGS" &&
                                model::codec_label("weird") == "WEIRD");
        check("labels: channels", model::channels_label(6) == "5.1" && model::channels_label(2) == "stereo");
        check("labels: duration", model::format_duration(6730.4) == "1:52:10" &&
                                  model::format_duration(95) == "1:35");
        check("labels: size", model::format_size(4200000000LL) == "4.2 GB" &&
                              model::format_size(880000000) == "880 MB");
        check("tail: last 2 non-empty lines", model::tail_lines("a\n\nb\nc\n\n", 2) == "b\nc");
    }

    // ── the queue: every verb through the one door, undo / redo exact ────────
    {
        struct F {
            model::Queue q;
            model::QueueJournal j{q};
            F() { q.set_door([this] { return j.open(); }); }
        };
        auto names = [](const model::Queue& q) {
            std::string o;
            for (const auto& id : q.ids()) o += model::queue::file_name(q.get(id)->path) + ",";
            return o;
        };
        auto snap = [](const model::Queue& q) {
            std::vector<std::pair<std::string, model::Job>> v;
            for (const auto& id : q.ids()) v.push_back({id, *q.get(id)});
            return v;
        };
        {
            F f;
            auto made = model::queue::add(f.j, f.q, {"/v/A.mkv", "/v/B.mkv", "/v/C.mkv"});
            check("queue/add: three rows, in order", made.size() == 3 && names(f.q) == "A.mkv,B.mkv,C.mkv,",
                  names(f.q));
            check("queue/add: one step, labelled", f.j.size() == 1 && f.j.undo_label() == "Add 3 Videos",
                  f.j.undo_label());
            check("queue/add: a path already queued is passed over",
                  model::queue::add(f.j, f.q, {"/v/B.mkv"}).empty() && f.j.size() == 1);
            model::queue::add(f.j, f.q, {"/v/D.mkv"});
            check("queue/add: one file names it", f.j.undo_label() == "Add “D.mkv”", f.j.undo_label());
            f.j.undo();
            check("queue/add: undo takes it off", names(f.q) == "A.mkv,B.mkv,C.mkv,");
            f.j.redo();
            check("queue/add: redo puts it back, same id", names(f.q) == "A.mkv,B.mkv,C.mkv,D.mkv,");
            check("queue: no write around the door", f.q.strays() == 0);
        }
        {
            F f;
            auto ids = model::queue::add(f.j, f.q, {"/v/A.mkv", "/v/B.mkv", "/v/C.mkv"});
            const auto before = snap(f.q);
            check("queue/remove: the middle one", model::queue::remove(f.j, f.q, {ids[1]}) &&
                  names(f.q) == "A.mkv,C.mkv,", names(f.q));
            check("queue/remove: labelled", f.j.undo_label() == "Remove “B.mkv”", f.j.undo_label());
            f.j.undo();
            check("queue/remove: undo -- back in its place, same id", snap(f.q) == before);
            f.q.status(ids[0]).state = model::JobState::Running;
            check("queue/remove: a running row is refused", !model::queue::remove(f.j, f.q, {ids[0]}) &&
                  f.q.count() == 3);
            check("queue/remove: the rest still go", model::queue::remove(f.j, f.q, {ids[0], ids[2]}) &&
                  names(f.q) == "A.mkv,B.mkv,", names(f.q));
            check("queue/neighbour: below, else above",
                  model::queue::neighbour(f.q, ids[0]) == ids[1] && model::queue::neighbour(f.q, ids[1]) == ids[0]);
        }
        {
            F f;
            auto ids = model::queue::add(f.j, f.q, {"/v/A.mkv", "/v/B.mkv", "/v/C.mkv"});
            check("queue/move: down", model::queue::move_down(f.j, f.q, ids[0]) && names(f.q) == "B.mkv,A.mkv,C.mkv,",
                  names(f.q));
            check("queue/move: up", model::queue::move_up(f.j, f.q, ids[2]) && names(f.q) == "B.mkv,C.mkv,A.mkv,",
                  names(f.q));
            check("queue/move: refused at the ends, no step",
                  !model::queue::move_up(f.j, f.q, ids[1]) && !model::queue::move_down(f.j, f.q, ids[0]) &&
                  f.j.size() == 3);
            f.j.undo(); f.j.undo();
            check("queue/move: undo twice -- the first order", names(f.q) == "A.mkv,B.mkv,C.mkv,", names(f.q));
        }
        {
            F f;
            auto ids = model::queue::add(f.j, f.q, {"/v/A.mkv", "/v/B.mkv", "/v/C.mkv", "/v/D.mkv"});
            f.q.status(ids[0]).state = model::JobState::Done;
            f.q.status(ids[1]).state = model::JobState::Waiting;
            f.q.status(ids[2]).state = model::JobState::Skipped;
            f.q.status(ids[3]).state = model::JobState::Waiting;
            check("queue: next waiting is the first in order", f.q.next_waiting() == ids[1]);
            check("queue/clear finished: done + skipped go", model::queue::clear_finished(f.j, f.q) &&
                  names(f.q) == "B.mkv,D.mkv,", names(f.q));
            f.j.undo();
            check("queue/clear finished: undo -- back, statuses with them",
                  names(f.q) == "A.mkv,B.mkv,C.mkv,D.mkv," &&
                  f.q.find_status(ids[0])->state == model::JobState::Done);
            model::queue::move_down(f.j, f.q, ids[1]);
            model::queue::move_down(f.j, f.q, ids[1]);
            check("queue: next waiting follows the order", f.q.next_waiting() == ids[3]);
            check("queue: no write around the door", f.q.strays() == 0);
            f.q.put("stray", model::Job{"/x.mkv", 99});
            check("queue: a write around the door is a stray", f.q.strays() == 1);
        }
        check("video: .mkv .MP4 yes", model::looks_like_video("/a/b.mkv") && model::looks_like_video("/a/B.MP4"));
        check("video: ours and .part no", !model::looks_like_video("/a/b.h264.mkv") &&
              !model::looks_like_video("/a/b.h264 (2).mkv") && !model::looks_like_video("/a/b.mkv.part"));
        check("video: .srt no", !model::looks_like_video("/a/b.srt"));
        {
            namespace fs = std::filesystem;
            const fs::path root = fs::temp_directory_path() / "vidpump_selftest_tree";
            fs::remove_all(root);
            fs::create_directories(root / "Season 1");
            for (const char* f : {"b.mkv", "a.mp4", "notes.txt", "a.h264.mkv", "Season 1/e1.mkv"})
                std::ofstream(root / f) << "x";
            const auto got = model::expand_paths({root.string(), "/elsewhere/single.mkv"});
            std::string o;
            for (const auto& g : got) o += fs::path(g).filename().string() + ",";
            check("folder: videos under it, sorted, recursive; a file passes through",
                  o == "e1.mkv,a.mp4,b.mkv,single.mkv,", o);
            fs::remove_all(root);
        }
    }

    // ── settings (s003) ──────────────────────────────────────────────────────
    {
        model::Settings d;
        check("settings: defaults are the house recipe", d.crf == 20 && d.preset == "slow" &&
              d.place == model::Place::Beside && !d.replace_original && !d.drop_image_subs);
        model::Settings s;
        s.crf = 18; s.preset = "medium"; s.place = model::Place::Folder; s.folder = "/srv/out";
        s.replace_original = true; s.drop_image_subs = true;
        check("settings: JSON round-trips", model::from_json(model::to_json(s)) == s);
        std::string note;
        auto bad = model::from_json(R"({"crf": 99, "preset": "ludicrous", "place": "folder", "folder": ""})", &note);
        check("settings: out of range clamped, bad preset -> slow, folder with no folder -> beside",
              bad.crf == model::kCrfMax && bad.preset == "slow" && bad.place == model::Place::Beside && !note.empty());
        check("settings: garbage -> defaults", model::from_json("{{{", &note) == model::Settings{} && !note.empty());
        auto part = model::from_json(R"({"crf": 22, "drop_image_subs": "yes"})");
        check("settings: a missing / wrong-typed field keeps its default",
              part.crf == 22 && !part.drop_image_subs && part.preset == "slow");
        const auto path = (std::filesystem::temp_directory_path() / "vidpump_selftest" / "settings.json").string();
        std::filesystem::remove_all(std::filesystem::path(path).parent_path());
        check("settings: a missing file is the defaults", model::load_settings(path) == model::Settings{});
        check("settings: save then load", model::save_settings(path, s) && model::load_settings(path) == s);
        std::filesystem::remove_all(std::filesystem::path(path).parent_path());
        check("settings: words", !model::crf_words(20).empty() && !model::preset_words("slow").empty());

        auto r = model::recipe_from(s);
        check("recipe: from the settings", r.crf == 18 && r.preset == "medium" && r.drop_image_subs);
        auto m = *model::parse_probe(kHevc);
        auto v = model::ffmpeg_args("/v/Movie.mkv", m, model::assess(m), r, "out.part");
        check("recipe: CRF + preset reach ffmpeg", pair_of(v, "-crf", "18") && pair_of(v, "-preset", "medium"));
        check("recipe: image subs dropped, text kept", !pair_of(v, "-map", "0:3") && pair_of(v, "-map", "0:4") &&
              pair_of(v, "-c:s:0", "copy") && !has(v, "-c:s:1"), join(v));

        std::set<std::string> disk;
        auto exists = [&](const std::string& p) { return disk.count(p) > 0; };
        check("place: one folder", model::output_path("/v/Movie.mkv", exists, "/srv/out") == "/srv/out/Movie.h264.mkv");
        disk.insert("/srv/out/Movie.h264.mkv");
        check("place: one folder, taken -> (2)",
              model::output_path("/v/Movie.mkv", exists, "/srv/out") == "/srv/out/Movie.h264 (2).mkv");
        check("replace: Movie.mkv keeps its name", model::replace_target("/v/Movie.mkv") == "/v/Movie.mkv");
        check("replace: an .mp4 becomes .mkv", model::replace_target("/v/Clip.mp4") == "/v/Clip.mkv");
    }

    // ── the queue across a restart (s004) ────────────────────────────────────
    {
        model::Queue q;
        model::QueueJournal j{q};
        q.set_door([&j] { return j.open(); });
        auto ids = model::queue::add(j, q, {"/v/A.mkv", "/v/B.mkv", "/v/C.mkv", "/v/D.mkv", "/v/E.mkv"});
        q.status(ids[0]).state = model::JobState::Done;
        q.status(ids[0]).out = "/v/A.h264.mkv";
        q.status(ids[0]).out_bytes = 1234;
        q.status(ids[0]).note = "Replaced";
        q.status(ids[1]).state = model::JobState::Failed;
        q.status(ids[1]).error = "boom";
        q.status(ids[2]).state = model::JobState::Running;
        q.status(ids[3]).state = model::JobState::Waiting;
        q.status(ids[4]).state = model::JobState::Skipped;
        const auto text = model::queue_to_json(q, "/v/C.h264.mkv.part");

        model::Queue r;
        model::QueueJournal rj{r};
        r.set_door([&rj] { return rj.open(); });
        std::string note;
        const auto stale = model::restore_queue(r, text, &note);
        std::string order;
        for (const auto& id : r.ids()) order += model::queue::file_name(r.get(id)->path) + ",";
        check("resume: every row, in order", order == "A.mkv,B.mkv,C.mkv,D.mkv,E.mkv,", order);
        const auto rid = r.ids();
        check("resume: done comes back done, with its file",
              r.status(rid[0]).state == model::JobState::Done && r.status(rid[0]).out == "/v/A.h264.mkv" &&
              r.status(rid[0]).out_bytes == 1234 && r.status(rid[0]).note == "Replaced");
        check("resume: failed comes back failed, with why",
              r.status(rid[1]).state == model::JobState::Failed && r.status(rid[1]).error == "boom");
        check("resume: running / waiting / skipped are looked at again",
              r.status(rid[2]).state == model::JobState::Probing &&
              r.status(rid[3]).state == model::JobState::Probing &&
              r.status(rid[4]).state == model::JobState::Probing);
        check("resume: the running row's .part is handed back for removal",
              stale.size() == 1 && stale[0] == "/v/C.h264.mkv.part");
        check("resume: no undo step, no stray", !rj.can_undo() && r.strays() == 0 && note.empty());
        model::Queue g;
        check("resume: garbage -> empty, said", model::restore_queue(g, "nope", &note).empty() &&
              g.count() == 0 && !note.empty());
        auto evil = model::queue_to_json(q, "/home/me/Documents/thesis.odt");
        model::Queue e;
        check("resume: only our own .part is ever offered for removal",
              model::restore_queue(e, evil).empty());
        const auto path = (std::filesystem::temp_directory_path() / "vidpump_selftest_q" / "queue.json").string();
        std::filesystem::remove_all(std::filesystem::path(path).parent_path());
        model::Queue f;
        check("resume: save then load", model::save_queue(path, q, "") &&
              model::load_queue(path, f).empty() && f.count() == 5);
        std::filesystem::remove_all(std::filesystem::path(path).parent_path());
    }

    // ── the look: sidebar, tints, stylesheet ─────────────────────────────────
    {
        namespace look = model::look;
        const auto problems = look::lint(look::vidpump_nav());
        check("look: the sidebar lints clean", problems.empty(), problems.empty() ? "" : problems.front());
        const std::string css = read_file(VIDPUMP_SOURCE_DIR "/resources/look.css");
        check("look: look.css read", !css.empty());
        auto defined = look::css_tints(css);
        std::sort(defined.begin(), defined.end());
        auto known = look::tints();
        std::sort(known.begin(), known.end());
        check("look: every tint defined, none extra", defined == known);
        check("look: no double hyphen in a CSS comment", !look::css_comment_has_double_hyphen(css));
        look::PageStates ps;
        check("look: begin, finish, reset", ps.begin() && !ps.begin() && ps.finish() && ps.reset());
        check("look: stop from running only", !ps.stop() && ps.begin() && ps.stop());
    }

    // ── shortcuts ────────────────────────────────────────────────────────────
    {
        const auto c = model::find_accel_collisions();
        check("shortcuts: no colliding chords", c.empty(), c.empty() ? "" : c.front());
        check("shortcuts: Ctrl+Return formats", model::format_accel("<Ctrl>Return") == "Ctrl+Enter");
    }

    std::cout << "-----------------------------------------------\n"
              << g_pass << " pass / " << g_fail << " fail\n";
    return g_fail == 0 ? 0 : 1;
}
