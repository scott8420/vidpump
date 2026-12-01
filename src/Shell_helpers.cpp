#include "Shell.hpp"
#include "Log.hpp"

#include <gtkmm/alertdialog.h>
#include <gtkmm/image.h>
#include <gtkmm/spinner.h>
#include <glibmm/miscutils.h>
#include <glibmm/main.h>

#include <cmath>
#include <cstdio>
#include <filesystem>

// Shell_helpers.cpp -- HELPERS. Probe, pump, paint. The decisions are the
// model's (model/Media, model/Pump); this file runs them and shows the result.

namespace vidpump {

namespace fs = std::filesystem;

namespace {

void clear(Gtk::Box& box) {
    while (auto* c = box.get_first_child()) box.remove(*c);
}

Gtk::Label* label(const std::string& text, const char* css = nullptr, bool markup = false) {
    auto* l = Gtk::make_managed<Gtk::Label>();
    if (markup) l->set_markup(text); else l->set_text(text);
    if (css) l->add_css_class(css);
    l->set_xalign(0.0f);
    l->set_wrap(true);
    return l;
}

// A card: a title with a status chip, a big word, lines under it.
Gtk::Box* card(const std::string& title, const std::string& big,
               const std::string& sub, const std::string& chip, const char* chip_css) {
    auto* c = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 4);
    c->add_css_class("card");
    c->set_size_request(170, -1);
    c->set_hexpand(true);
    auto* head = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 6);
    auto* t = label(title, "card-title");
    t->set_hexpand(true);
    head->append(*t);
    if (!chip.empty()) {
        auto* ch = Gtk::make_managed<Gtk::Label>(chip);
        ch->add_css_class("status-chip");
        if (chip_css) ch->add_css_class(chip_css);
        head->append(*ch);
    }
    c->append(*head);
    auto* b = label(big, "card-big");
    b->set_wrap(false);
    b->set_ellipsize(Pango::EllipsizeMode::END);
    c->append(*b);
    if (!sub.empty()) c->append(*label(sub, "card-sub"));
    return c;
}

std::string lang_or(const std::string& lang, const std::string& alt = "") {
    return lang.empty() || lang == "und" ? alt : lang;
}

std::string pct(double f) {
    char b[16];
    std::snprintf(b, sizeof b, "%d%%", int(std::floor(f * 100.0)));
    return b;
}

std::string speed_label(double s) {
    if (s <= 0) return "";
    char b[16];
    std::snprintf(b, sizeof b, "%.1f×", s);
    return b;
}

}  // namespace

// ── tools ───────────────────────────────────────────────────────────────────
// ffmpeg and ffprobe on PATH, and an ffmpeg with libx264 + aac. Fedora's own
// ffmpeg-free has no libx264; RPM Fusion's ffmpeg does. Said once, on the
// empty page, in words a person can act on.
void Shell::check_tools() {
    std::vector<std::string> missing;
    if (Glib::find_program_in_path("ffmpeg").empty())  missing.push_back("ffmpeg");
    if (Glib::find_program_in_path("ffprobe").empty()) missing.push_back("ffprobe");
    if (!missing.empty()) {
        m_has_x264 = m_has_aac = false;
        m_tools_problem = (missing.size() == 2 ? "ffmpeg and ffprobe are" : missing[0] + " is") +
                          std::string(" not installed. On Fedora, with RPM Fusion enabled:\n"
                                      "sudo dnf install ffmpeg");
        paint_empty();
        update_actions();
        return;
    }
    std::string why;
    Runner::capture({"ffmpeg", "-hide_banner", "-encoders"},
        [this](bool, const std::string& out, const std::string&) {
            m_has_x264 = model::has_encoder(out, "libx264");
            m_has_aac  = model::has_encoder(out, "aac");
            if (auto lg = log::get(log::Area::Probe))
                lg->info("encoders: libx264 {}, aac {}", m_has_x264 ? "yes" : "NO", m_has_aac ? "yes" : "NO");
            if (!m_has_x264)
                m_tools_problem = "This ffmpeg can't make H.264 (no libx264 -- Fedora's stock ffmpeg-free).\n"
                                  "Swap in RPM Fusion's: sudo dnf swap ffmpeg-free ffmpeg --allowerasing";
            else if (!m_has_aac)
                m_tools_problem = "This ffmpeg has no AAC encoder.";
            paint_empty();
            if (m_info) paint_loaded();
            update_actions();
        }, &why);
}

// ── probe ───────────────────────────────────────────────────────────────────
void Shell::load_file(const std::string& path) {
    if (m_runner.running() || m_probing) return;
    std::string why;
    m_probing = true;
    update_actions();
    clear(m_loaded);
    auto* sp = Gtk::make_managed<Gtk::Spinner>();
    sp->add_css_class("big");
    sp->start();
    m_loaded.append(*sp);
    m_loaded.append(*label("Looking at " + fs::path(path).filename().string() + "...", "hero-sub"));
    m_start.set_visible_child("loaded");
    if (auto lg = log::get(log::Area::Probe)) lg->info("probe: {}", path);
    const bool started = Runner::capture(model::ffprobe_args(path),
        [this, path](bool ok, const std::string& out, const std::string& err) {
            probe_done(path, ok, out, err);
        }, &why);
    if (!started) {
        m_probing = false;
        show_error("ffprobe didn't start", why);
        paint_empty();
        update_actions();
    }
}

void Shell::probe_done(const std::string& path, bool ok, const std::string& out, const std::string& err) {
    m_probing = false;
    std::string why;
    std::optional<model::MediaInfo> info;
    if (ok) info = model::parse_probe(out, &why);
    else    why = model::tail_lines(err, 4);
    if (!info) {
        if (auto lg = log::get(log::Area::Probe)) lg->warn("probe failed: {}", why);
        show_error("That doesn't look like a video ffprobe can read.",
                   fs::path(path).filename().string() + (why.empty() ? "" : "\n\n" + why));
        if (m_info) paint_loaded(); else paint_empty();
        update_actions();
        return;
    }
    m_path   = path;
    m_info   = std::move(info);
    m_assess = model::assess(*m_info);
    if (auto lg = log::get(log::Area::Probe))
        lg->info("probe: {} -> {}", fs::path(path).filename().string(), model::verdict_name(m_assess.verdict));
    paint_loaded();
    update_actions();
}

// ── pump ────────────────────────────────────────────────────────────────────
void Shell::start_pump() {
    m_out  = model::output_path(m_path, [](const std::string& p) {
        std::error_code ec;
        return fs::exists(p, ec);
    });
    m_part = model::part_path(m_out);
    m_progress = model::ProgressReader{};
    m_started = std::chrono::steady_clock::now();
    const auto argv = model::ffmpeg_args(m_path, *m_info, m_assess, model::Recipe{}, m_part);
    std::string why;
    const bool ok = m_runner.start(argv,
        [this](const std::string& line) { pump_line(line); },
        [this](bool good, bool stopped, const std::string& err) { pump_finished(good, stopped, err); },
        &why);
    if (!ok) {
        m_states.stop();
        show_error("ffmpeg didn't start", why);
        show_state();
        update_actions();
        return;
    }
    m_run_name.set_text(fs::path(m_path).filename().string() + "  →  " + fs::path(m_out).filename().string());
    paint_progress();
    show_state();
    update_actions();
}

void Shell::pump_line(const std::string& line) {
    if (m_progress.feed(line)) paint_progress();
}

void Shell::pump_finished(bool ok, bool stopped, const std::string& err) {
    m_took = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_started).count();
    std::error_code ec;
    if (ok) {
        fs::rename(m_part, m_out, ec);
        if (ec) {
            ok = false;
            m_fail_text = "Finished, but the file couldn't be renamed from .part:\n" + ec.message();
        }
    }
    if (!ok) fs::remove(m_part, ec);   // never leave a half file behind

    if (stopped) {
        m_outcome = Outcome::Stopped;
        if (auto lg = log::get(log::Area::Pump)) lg->info("stopped after {:.0f} s; .part removed", m_took);
        m_states.stop();                // running -> start: the file is still open
        m_just_stopped = true;
        paint_loaded();
    } else {
        m_outcome = ok ? Outcome::Done : Outcome::Failed;
        if (!ok && m_fail_text.empty()) m_fail_text = model::tail_lines(err, 8);
        if (auto lg = log::get(log::Area::Pump))
            lg->info("{} in {:.0f} s", ok ? "done" : "FAILED", m_took);
        m_states.finish();
        paint_results();
    }
    show_state();
    update_actions();
    if (m_quitting) close();
}

// ── paint ───────────────────────────────────────────────────────────────────
void Shell::paint_empty() {
    if (!m_tools_note) return;
    m_tools_note->set_text(m_tools_problem);
    m_tools_note->set_visible(!m_tools_problem.empty());
    if (!m_info && !m_probing) m_start.set_visible_child("empty");
}

void Shell::paint_loaded() {
    clear(m_loaded);
    if (!m_info) { paint_empty(); return; }
    const auto& m = *m_info;
    const auto& a = m_assess;
    const bool converting = a.verdict == model::Verdict::Convert;

    auto* name = label(fs::path(m_path).filename().string(), "hero-title");
    name->set_xalign(0.5f);
    name->set_justify(Gtk::Justification::CENTER);
    name->set_max_width_chars(40);
    m_loaded.append(*name);
    auto* where = label(fs::path(m_path).parent_path().string(), "dim");
    where->set_xalign(0.5f);
    where->set_wrap(false);
    where->set_ellipsize(Pango::EllipsizeMode::MIDDLE);
    m_loaded.append(*where);

    // The four cards.
    auto* row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 12);
    row->set_homogeneous(true);
    row->set_margin_top(8);
    if (const auto* v = m.main_video()) {
        std::string sub = std::to_string(v->width) + "×" + std::to_string(v->height) + " · " +
                          std::to_string(v->bit_depth) + "-bit";
        if (const auto f = model::format_fps(v->fps); !f.empty()) sub += " · " + f + " fps";
        if (!v->hdr.empty()) sub += "\n" + v->hdr;
        const bool ok = v->codec == "h264" && v->bit_depth == 8;
        const bool skip = a.verdict == model::Verdict::Skip;
        row->append(*card("Video", model::codec_label(v->codec), sub,
                          ok ? "plays" : skip ? "keep" : "→ H.264",
                          ok ? "ok" : skip ? "dim" : "note"));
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
        const bool skip = a.verdict == model::Verdict::Skip;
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
        row->append(*card("Subtitles", m.subs.empty() ? "None" : std::to_string(m.subs.size()), sub,
                          m.subs.empty() ? "" : image ? "image" : "kept", image ? "note" : "ok"));
    }
    {
        std::string c = m.container == "matroska" ? "MKV" : m.container == "mov" ? "MP4" : model::codec_label(m.container);
        row->append(*card("File", c, model::format_size(m.size) + "\n" + model::format_duration(m.duration),
                          "", nullptr));
    }
    m_loaded.append(*row);

    // The verdict.
    auto* head = label(a.headline, "hero-sub");
    head->set_xalign(0.5f);
    head->set_margin_top(10);
    head->add_css_class(a.verdict == model::Verdict::Skip ? "note"
                        : a.verdict == model::Verdict::Ready ? "ok" : "hero-sub");
    m_loaded.append(*head);
    for (const auto& n : a.notes) {
        auto* l = label(n, "dim");
        l->set_xalign(0.5f);
        l->set_justify(Gtk::Justification::CENTER);
        m_loaded.append(*l);
    }
    if (m_just_stopped) {
        auto* l = label("Stopped -- the unfinished file was removed.", "note");
        l->set_xalign(0.5f);
        m_loaded.append(*l);
        m_just_stopped = false;
    }

    // The orb, when there's something to do.
    const bool can = (converting && m_has_x264 && m_has_aac) ||
                     (a.verdict == model::Verdict::AudioOnly && m_has_aac);
    if (converting || a.verdict == model::Verdict::AudioOnly) {
        const auto out = model::output_path(m_path, [](const std::string& p) {
            std::error_code ec;
            return fs::exists(p, ec);
        });
        auto* saves = label("Saves as " + fs::path(out).filename().string(), "dim");
        saves->set_xalign(0.5f);
        m_loaded.append(*saves);
        auto* orb = Gtk::make_managed<Gtk::Button>("Convert");
        orb->add_css_class("orb");
        orb->set_halign(Gtk::Align::CENTER);
        orb->set_margin_top(10);
        orb->set_action_name("win.convert");
        m_loaded.append(*orb);
        if (!can && !m_tools_problem.empty()) {
            auto* l = label(m_tools_problem, "note");
            l->set_xalign(0.5f);
            l->set_justify(Gtk::Justification::CENTER);
            l->set_selectable(true);
            m_loaded.append(*l);
        }
    }
    auto* other = Gtk::make_managed<Gtk::Button>("Open Another...");
    other->add_css_class("ghost");
    other->set_halign(Gtk::Align::CENTER);
    other->set_margin_top(6);
    other->set_action_name("win.open");
    m_loaded.append(*other);
    m_start.set_visible_child("loaded");
}

void Shell::paint_progress() {
    const auto& p = m_progress.now();
    const double dur = m_info ? m_info->duration : 0;
    const double f = model::fraction(p, dur);
    if (p.out_time <= 0 && !p.ended) {
        m_run_pct.set_text("0%");
        m_run_bar.set_fraction(0);
        m_run_caption.set_text("Starting...");
        return;
    }
    m_run_pct.set_text(pct(f));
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

void Shell::paint_results() {
    clear(m_results);
    const bool done = m_outcome == Outcome::Done;
    auto* hero = Gtk::make_managed<Gtk::Image>();
    hero->set_from_icon_name(done ? "vidpump-hero-done" : "dialog-warning-symbolic");
    hero->set_pixel_size(done ? 128 : 72);
    m_results.append(*hero);
    auto* title = label(done ? "Done" : "That didn't work", "hero-title");
    title->set_xalign(0.5f);
    m_results.append(*title);

    if (done) {
        std::error_code ec;
        const auto after = std::int64_t(fs::file_size(m_out, ec));
        const auto before = m_info ? m_info->size : 0;
        auto* sub = label("Took " + model::format_duration(m_took) +
                          (m_took > 0 && m_info ? "  ·  " + speed_label(m_info->duration / m_took) : ""),
                          "hero-sub");
        sub->set_xalign(0.5f);
        m_results.append(*sub);
        auto* row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 12);
        row->set_homogeneous(true);
        row->set_margin_top(8);
        std::string was = m_info && m_info->main_video() ? model::codec_label(m_info->main_video()->codec) : "";
        row->append(*card("Before", model::format_size(before), was, "", nullptr));
        row->append(*card("After", ec ? "--" : model::format_size(after), "H.264 + AAC", "plays", "ok"));
        if (!ec && before > 0) {
            const double r = double(after) / double(before);
            char b[32];
            std::snprintf(b, sizeof b, "%+.0f%%", (r - 1.0) * 100.0);
            row->append(*card("Size", b, r > 1 ? "bigger -- H.264 needs more room" : "smaller", "", nullptr));
        }
        m_results.append(*row);
        auto* path = label(m_out, "dim");
        path->set_xalign(0.5f);
        path->set_selectable(true);
        path->set_wrap(false);
        path->set_ellipsize(Pango::EllipsizeMode::MIDDLE);
        path->set_max_width_chars(70);
        m_results.append(*path);
    } else {
        auto* box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 6);
        box->add_css_class("detail");
        box->set_size_request(520, -1);
        auto* t = label(m_fail_text.empty() ? "ffmpeg stopped without saying why." : m_fail_text, "stop");
        t->set_selectable(true);
        t->add_css_class("monospace");
        box->append(*t);
        m_results.append(*box);
        m_fail_text.clear();
    }

    auto* bar = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 12);
    bar->set_halign(Gtk::Align::CENTER);
    bar->set_margin_top(14);
    if (done) {
        auto* show = Gtk::make_managed<Gtk::Button>("Show in Files");
        show->add_css_class("act");
        show->set_action_name("win.show-in-files");
        bar->append(*show);
    }
    auto* again = Gtk::make_managed<Gtk::Button>(done ? "Convert Another" : "Back");
    again->add_css_class("ghost");
    again->set_action_name("win.again");
    bar->append(*again);
    m_results.append(*bar);
}

void Shell::show_state() {
    m_conv.set_visible_child(model::look::name(m_states.state()));
}

void Shell::update_actions() {
    const bool running = m_runner.running();
    const bool start = m_states.state() == model::look::State::Start;
    m_act_open->set_enabled(!running && !m_probing && m_states.state() != model::look::State::Running);
    const bool needs_x264 = m_assess.verdict == model::Verdict::Convert;
    const bool doable = m_info && (m_assess.verdict == model::Verdict::Convert ||
                                   m_assess.verdict == model::Verdict::AudioOnly);
    m_act_convert->set_enabled(start && !running && !m_probing && doable && m_has_aac &&
                               (!needs_x264 || m_has_x264));
    m_act_stop->set_enabled(running);
}

void Shell::show_error(const std::string& heading, const std::string& detail) {
    if (auto lg = log::get(log::Area::Shell)) lg->warn("{}: {}", heading, detail);
    auto alert = Gtk::AlertDialog::create(heading);
    alert->set_detail(detail);
    alert->show(*this);
}

}  // namespace vidpump
