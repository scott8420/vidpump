#include "Shell.hpp"
#include "Log.hpp"

#include <gtkmm/image.h>
#include <gtkmm/listboxrow.h>
#include <gtkmm/spinner.h>
#include <glibmm/main.h>

#include <cmath>
#include <cstdio>
#include <filesystem>

// Shell_paint.cpp -- PAINT. The queue's rows, the selected file's cards, the
// running page, the results. Reads the model; changes nothing in it.

namespace vidpump {

namespace fs = std::filesystem;
using model::JobState;

namespace {

void clear(Gtk::Box& box) {
    while (auto* c = box.get_first_child()) box.remove(*c);
}

Gtk::Label* label(const std::string& text, const char* css = nullptr) {
    auto* l = Gtk::make_managed<Gtk::Label>(text);
    if (css) l->add_css_class(css);
    l->set_xalign(0.0f);
    l->set_wrap(true);
    return l;
}

Gtk::Label* chip(const std::string& text, const char* css) {
    auto* c = Gtk::make_managed<Gtk::Label>(text);
    c->add_css_class("status-chip");
    if (css) c->add_css_class(css);
    c->set_valign(Gtk::Align::CENTER);
    return c;
}

Gtk::Box* card(const std::string& title, const std::string& big,
               const std::string& sub, const std::string& chip_text, const char* chip_css) {
    auto* c = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 4);
    c->add_css_class("card");
    c->set_size_request(150, -1);
    c->set_hexpand(true);
    auto* head = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 6);
    auto* t = label(title, "card-title");
    t->set_hexpand(true);
    head->append(*t);
    if (!chip_text.empty()) head->append(*chip(chip_text, chip_css));
    c->append(*head);
    auto* b = label(big, "card-big");
    b->set_wrap(false);
    b->set_ellipsize(Pango::EllipsizeMode::END);
    c->append(*b);
    if (!sub.empty()) c->append(*label(sub, "card-sub"));
    return c;
}

std::string lang_or(const std::string& lang) { return lang == "und" ? "" : lang; }

std::string speed_label(double s) {
    if (s <= 0) return "";
    char b[16];
    std::snprintf(b, sizeof b, "%.1f×", s);
    return b;
}

// What the row says it is, and its chip.
struct Face { std::string chip; const char* css; };
Face face(const model::JobStatus& s) {
    switch (s.state) {
        case JobState::Probing:    return {"looking", "dim"};
        case JobState::Unreadable: return {"can't read", "stop"};
        case JobState::Waiting:
            return {s.assess.verdict == model::Verdict::AudioOnly ? "audio only" : "to convert", "note"};
        case JobState::Ready:      return {"ready", "ok"};
        case JobState::Skipped:    return {"skipped", "dim"};
        case JobState::Running:    return {"converting", "note"};
        case JobState::Done:       return {"done", "ok"};
        case JobState::Failed:     return {"failed", "stop"};
    }
    return {"", nullptr};
}

// "HEVC 10-bit 1080p · DTS 5.1 +1 · 4.2 GB · 1:52:10"
std::string row_line(const model::JobStatus& s) {
    if (s.state == JobState::Unreadable || s.state == JobState::Failed) {
        // One line on the row (the last thing it said); all of it in the detail.
        std::string last = model::tail_lines(s.error, 1);
        return (s.state == JobState::Failed ? "Failed: " : "Can't read: ") + last;
    }
    if (!s.info) {
        // A row restored as Done is not probed again: say what it became.
        if (s.state == JobState::Done)
            return "Converted  \u2192  " + model::format_size(s.out_bytes) + "  \u00b7  " +
                   fs::path(s.out).filename().string();
        return "";
    }
    const auto& m = *s.info;
    std::string o;
    if (const auto* v = m.main_video()) {
        o = model::codec_label(v->codec);
        if (v->bit_depth > 8) o += " " + std::to_string(v->bit_depth) + "-bit";
        o += " " + std::to_string(v->height) + "p";
        if (!v->hdr.empty()) o += " " + v->hdr;
    }
    if (!m.audio.empty()) {
        o += "  ·  " + model::codec_label(m.audio[0].codec);
        if (const auto ch = model::channels_label(m.audio[0].channels); !ch.empty()) o += " " + ch;
        if (m.audio.size() > 1) o += " +" + std::to_string(m.audio.size() - 1);
    }
    o += "  ·  " + model::format_size(m.size) + "  ·  " + model::format_duration(m.duration);
    if (s.state == JobState::Done) o += "  →  " + model::format_size(s.out_bytes);
    return o;
}

}  // namespace

// Many writes in one verb (Clear Finished, an undo of a big Add) repaint once.
void Shell::queue_repaint() {
    if (m_repaint_queued) return;
    m_repaint_queued = true;
    Glib::signal_idle().connect_once([this] {
        m_repaint_queued = false;
        save_queue();   // s004: every change, once per idle
        if (!m_sel.empty() && !m_queue.get(m_sel))
            m_sel = m_queue.count() ? m_queue.ids().front() : std::string{};
        paint_start();
        update_actions();
        probe_next();   // an undo can bring back a row that was never looked at
    });
}

void Shell::paint_start() {
    if (m_tools_note) {
        m_tools_note->set_text(m_tools_problem);
        m_tools_note->set_visible(!m_tools_problem.empty());
    }
    if (m_queue.count() == 0) {
        m_start.set_visible_child("empty");
        return;
    }
    paint_queue();
    paint_detail();
    m_start.set_visible_child("queue");
}

void Shell::paint_queue() {
    m_painting = true;
    while (auto* c = m_list.get_first_child()) m_list.remove(*c);
    int convert = 0, ready = 0, skipped = 0, done = 0, bad = 0, looking = 0;
    for (const auto& id : m_queue.ids()) {
        const auto job = *m_queue.get(id);
        const auto& st = m_queue.status(id);
        switch (st.state) {
            case JobState::Waiting: case JobState::Running: ++convert; break;
            case JobState::Ready:   ++ready;   break;
            case JobState::Skipped: ++skipped; break;
            case JobState::Done:    ++done;    break;
            case JobState::Failed: case JobState::Unreadable: ++bad; break;
            case JobState::Probing: ++looking; break;
        }
        auto* row = Gtk::make_managed<Gtk::ListBoxRow>();
        row->set_name(id);
        auto* box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 10);
        box->set_margin_start(6);
        box->set_margin_end(6);
        box->set_margin_top(4);
        box->set_margin_bottom(4);
        auto* text = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 2);
        text->set_hexpand(true);
        auto* name = label(model::queue::file_name(job.path), "card-title");
        name->set_wrap(false);
        name->set_ellipsize(Pango::EllipsizeMode::MIDDLE);
        text->append(*name);
        if (const auto line = row_line(st); !line.empty()) {
            auto* l = label(line, "card-sub");
            l->set_wrap(false);
            l->set_ellipsize(Pango::EllipsizeMode::END);
            text->append(*l);
        }
        box->append(*text);
        if (st.state == JobState::Probing) {
            auto* sp = Gtk::make_managed<Gtk::Spinner>();
            sp->start();
            box->append(*sp);
        }
        const auto f = face(st);
        box->append(*chip(f.chip, f.css));
        row->set_child(*box);
        m_list.append(*row);
    }
    m_painting = false;
    select(m_sel);

    const auto n = m_queue.count();
    m_q_title.set_text(std::to_string(n) + (n == 1 ? " video" : " videos"));
    std::string sum;
    auto add = [&](int k, const char* what) {
        if (k <= 0) return;
        if (!sum.empty()) sum += "  ·  ";
        sum += std::to_string(k) + " " + what;
    };
    add(convert, "to convert");
    add(looking, "being looked at");
    add(done, "done");
    add(ready, "ready as they are");
    add(skipped, "skipped (4K / HDR)");
    add(bad, bad == 1 ? "problem" : "problems");
    m_q_summary.set_text(sum);
    m_orb.set_label(convert > 0 ? "Convert\n" + std::to_string(convert) : "Convert");
    m_orb.set_visible(convert > 0 || looking > 0);

    std::string note;
    if (m_just_stopped) note = "Stopped -- the unfinished file was removed. Convert picks up where it left off.";
    if (!m_tools_problem.empty()) note += (note.empty() ? "" : "\n") + m_tools_problem;
    m_q_note.set_text(note);
    m_q_note.set_visible(!note.empty());
}

// The selected file: four cards and the verdict, or why it can't be read.
void Shell::paint_detail() {
    clear(m_detail);
    if (m_sel.empty() || !m_queue.get(m_sel)) return;
    const auto& st = m_queue.status(m_sel);
    if (st.state == JobState::Unreadable || st.state == JobState::Failed) {
        auto* box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 4);
        box->add_css_class("detail");
        box->append(*label(st.state == JobState::Failed ? "ffmpeg said:" : "ffprobe said:", "card-title"));
        auto* t = label(st.error, "stop");
        t->set_selectable(true);
        t->add_css_class("monospace");
        box->append(*t);
        m_detail.append(*box);
        return;
    }
    if (!st.info) {
        // A restored Done row whose original is gone (Replace put it in the
        // Trash): no cards to draw, just what happened.
        if (st.state == JobState::Done) {
            auto* say = label("Done: " + st.out + (st.note.empty() ? "" : "\n" + st.note), "ok");
            say->set_selectable(true);
            m_detail.append(*say);
        }
        return;
    }
    const auto& m = *st.info;
    const auto& a = st.assess;
    const bool skip = a.verdict == model::Verdict::Skip;

    auto* row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 12);
    row->set_homogeneous(true);
    if (const auto* v = m.main_video()) {
        std::string sub = std::to_string(v->width) + "×" + std::to_string(v->height) + " · " +
                          std::to_string(v->bit_depth) + "-bit";
        if (const auto f = model::format_fps(v->fps); !f.empty()) sub += " · " + f + " fps";
        if (!v->hdr.empty()) sub += "\n" + v->hdr;
        const bool ok = v->codec == "h264" && v->bit_depth == 8;
        row->append(*card("Video", model::codec_label(v->codec), sub,
                          ok ? "plays" : skip ? "keep" : "→ H.264", ok ? "ok" : skip ? "dim" : "note"));
    } else {
        row->append(*card("Video", "None", "", "", nullptr));
    }
    {
        std::string big = "None", sub;
        int non_aac = 0;
        for (const auto& au : m.audio) {
            if (au.codec != "aac") ++non_aac;
            if (!sub.empty()) sub += "\n";
            sub += model::codec_label(au.codec);
            if (const auto ch = model::channels_label(au.channels); !ch.empty()) sub += " " + ch;
            if (const auto l = lang_or(au.lang); !l.empty()) sub += " · " + l;
        }
        if (!m.audio.empty()) {
            big = model::codec_label(m.audio[0].codec);
            if (m.audio.size() > 1) big += " +" + std::to_string(m.audio.size() - 1);
        }
        row->append(*card("Audio", big, sub,
                          m.audio.empty() ? "" : non_aac == 0 ? "plays" : skip ? "keep" : "→ AAC",
                          non_aac == 0 ? "ok" : skip ? "dim" : "note"));
    }
    {
        std::string sub;
        int image = 0;
        for (const auto& s : m.subs) {
            if (s.image) ++image;
            if (!sub.empty()) sub += "\n";
            sub += model::codec_label(s.codec);
            if (const auto l = lang_or(s.lang); !l.empty()) sub += " · " + l;
            if (s.forced) sub += " (forced)";
        }
        const bool drop = image && m_settings.drop_image_subs && !skip;
        row->append(*card("Subtitles", m.subs.empty() ? "None" : std::to_string(m.subs.size()), sub,
                          m.subs.empty() ? "" : drop ? "image dropped" : image ? "image" : "kept",
                          drop ? "dim" : image ? "note" : "ok"));
    }
    {
        const std::string c = m.container == "matroska" ? "MKV" : m.container == "mov" ? "MP4"
                                                                 : model::codec_label(m.container);
        row->append(*card("File", c, model::format_size(m.size) + "\n" + model::format_duration(m.duration),
                          "", nullptr));
    }
    m_detail.append(*row);

    std::string words = a.headline;
    for (const auto& n : a.notes) words += "  " + n;
    if (st.state == JobState::Done) {
        words = "Done in " + model::format_duration(st.took) + ": " + st.out;
        if (!st.note.empty()) words += "\n" + st.note;
    }
    auto* say = label(words, st.state == JobState::Done ? "ok" : skip ? "note" : "dim");
    say->set_selectable(st.state == JobState::Done);
    m_detail.append(*say);
}

void Shell::paint_progress() {
    const auto& p = m_progress.now();
    const auto* st = m_run_id.empty() ? nullptr : m_queue.find_status(m_run_id);
    const double dur = st && st->info ? st->info->duration : 0;
    const double f = model::fraction(p, dur);
    if (p.out_time <= 0 && !p.ended) {
        m_run_pct.set_text("0%");
        m_run_bar.set_fraction(0);
        m_run_caption.set_text("Starting...");
        return;
    }
    char pct[16];
    std::snprintf(pct, sizeof pct, "%d%%", int(std::floor(f * 100.0)));
    m_run_pct.set_text(pct);
    m_run_bar.set_fraction(f);
    std::string cap;
    auto add = [&](const std::string& s) {
        if (s.empty()) return;
        if (!cap.empty()) cap += "  ·  ";
        cap += s;
    };
    add(speed_label(p.speed));
    add(model::left_label(model::seconds_left(p, dur)));
    // Matroska writes in clusters: the first KB mean nothing yet.
    if (p.bytes >= 1000000) add(model::format_size(p.bytes) + " written");
    m_run_caption.set_text(cap);
}

// The batch: how many converted, how many failed, the sizes; the first
// failure's words; Show in Files for the last one done.
void Shell::paint_results() {
    clear(m_results);
    int done = 0, failed = 0;
    std::int64_t before = 0, after = 0;
    double took = 0;
    std::string first_fail, first_fail_name, last_out;
    for (const auto& id : m_batch) {
        const auto* st = m_queue.find_status(id);
        if (!st) continue;
        took += st->took;
        if (st->state == JobState::Done) {
            ++done;
            before += st->info ? st->info->size : 0;
            after  += st->out_bytes;
            last_out = st->out;
        } else if (st->state == JobState::Failed) {
            ++failed;
            if (first_fail.empty()) {
                first_fail = st->error;
                if (auto j = m_queue.get(id)) first_fail_name = model::queue::file_name(j->path);
            }
        }
    }
    m_out = last_out;
    const bool clean = failed == 0 && done > 0;
    notify_batch(done, failed, before, after);

    auto* hero = Gtk::make_managed<Gtk::Image>();
    hero->set_from_icon_name(clean ? "vidpump-hero-done" : "dialog-warning-symbolic");
    hero->set_pixel_size(clean ? 128 : 72);
    m_results.append(*hero);
    auto* title = label(clean ? "Done" : done > 0 ? "Done, with problems" : "That didn't work", "hero-title");
    title->set_xalign(0.5f);
    m_results.append(*title);
    auto* sub = label("Took " + model::format_duration(took), "hero-sub");
    sub->set_xalign(0.5f);
    m_results.append(*sub);

    auto* row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 12);
    row->set_homogeneous(true);
    row->set_margin_top(8);
    row->append(*card("Converted", std::to_string(done), done == 1 ? "video" : "videos", done ? "plays" : "",
                      "ok"));
    if (failed) row->append(*card("Failed", std::to_string(failed), "see below", "", nullptr));
    if (done) {
        row->append(*card("Before", model::format_size(before), "", "", nullptr));
        std::string change;
        if (before > 0) {
            char b[32];
            std::snprintf(b, sizeof b, "%+.0f%%", (double(after) / double(before) - 1.0) * 100.0);
            change = b;
        }
        row->append(*card("After", model::format_size(after), change, "", nullptr));
    }
    m_results.append(*row);

    if (!first_fail.empty()) {
        auto* box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 6);
        box->add_css_class("detail");
        box->set_size_request(520, -1);
        box->append(*label(first_fail_name + ":", "card-title"));
        auto* t = label(first_fail, "stop");
        t->set_selectable(true);
        t->add_css_class("monospace");
        box->append(*t);
        m_results.append(*box);
    }

    auto* bar = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 12);
    bar->set_halign(Gtk::Align::CENTER);
    bar->set_margin_top(14);
    if (!last_out.empty()) {
        auto* show = Gtk::make_managed<Gtk::Button>("Show in Files");
        show->add_css_class("act");
        show->set_action_name("win.show-in-files");
        bar->append(*show);
    }
    auto* back = Gtk::make_managed<Gtk::Button>("Back to the Queue");
    back->add_css_class("ghost");
    back->set_action_name("win.again");
    bar->append(*back);
    m_results.append(*bar);
}

void Shell::paint_settings() {
    m_painting_settings = true;
    const auto& s = m_settings;
    m_set_crf.set_value(s.crf);
    m_set_crf_words.set_text(model::crf_words(s.crf));
    const auto& p = model::presets();
    for (std::size_t i = 0; i < p.size(); ++i)
        if (p[i] == s.preset) m_set_preset.set_selected(guint(i));
    m_set_preset_words.set_text(model::preset_words(s.preset));
    (s.place == model::Place::Folder ? m_set_folder : m_set_beside).set_active(true);
    m_set_folder_pick.set_label(s.folder.empty() ? "Choose..." : fs::path(s.folder).filename().string());
    if (!s.folder.empty()) m_set_folder_pick.set_tooltip_text(s.folder);
    m_set_replace.set_active(s.replace_original);
    // Replacing puts the new file where the original was: the place is moot.
    m_set_beside.set_sensitive(!s.replace_original);
    m_set_folder.set_sensitive(!s.replace_original);
    m_set_folder_pick.set_sensitive(!s.replace_original);
    m_set_replace_words.set_text(s.replace_original
        ? "On: when a video is done, the original goes to the Trash and the new file takes its name "
          "(Movie.mkv). If the Trash can't take it, the original stays and the new file keeps .h264."
        : "Off: the original is never touched.");
    m_set_replace_words.remove_css_class("note");
    if (s.replace_original) m_set_replace_words.add_css_class("note");
    (s.drop_image_subs ? m_set_subs_drop : m_set_subs_keep).set_active(true);
    m_painting_settings = false;
}

void Shell::show_state() {
    m_conv.set_visible_child(model::look::name(m_states.state()));
}

}  // namespace vidpump
