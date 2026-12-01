#include "Shell.hpp"
#include "Log.hpp"

#include <gtkmm/alertdialog.h>
#include <giomm/file.h>
#include <giomm/notification.h>
#include <gtkmm/application.h>
#include <glibmm/main.h>
#include <glibmm/miscutils.h>

#include <filesystem>

// Shell_helpers.cpp -- HELPERS. Getting files into the queue, probing them one
// at a time, and walking the batch. The decisions are the model's; painting
// is Shell_paint.cpp.

namespace vidpump {

namespace fs = std::filesystem;

// ── tools ───────────────────────────────────────────────────────────────────
// ffmpeg and ffprobe on PATH, and an ffmpeg with libx264 + aac. Fedora's own
// ffmpeg-free has no libx264; RPM Fusion's ffmpeg does.
void Shell::check_tools() {
    std::vector<std::string> missing;
    if (Glib::find_program_in_path("ffmpeg").empty())  missing.push_back("ffmpeg");
    if (Glib::find_program_in_path("ffprobe").empty()) missing.push_back("ffprobe");
    if (!missing.empty()) {
        m_has_x264 = m_has_aac = false;
        m_tools_problem = (missing.size() == 2 ? "ffmpeg and ffprobe are" : missing[0] + " is") +
                          std::string(" not installed. On Fedora, with RPM Fusion enabled:\n"
                                      "sudo dnf install ffmpeg");
        paint_start();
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
            paint_start();
            update_actions();
        }, &why);
}

// ── into the queue ──────────────────────────────────────────────────────────
// Folders become the videos under them; files already queued are passed
// over (model::queue::add). One undo step for the lot.
void Shell::add_paths(const std::vector<std::string>& paths) {
    const auto files = model::expand_paths(paths);
    if (files.empty()) {
        if (!paths.empty()) show_error("No videos there.", "Nothing that looks like a video was found.");
        return;
    }
    const auto made = model::queue::add(m_journal, m_queue, files);
    if (auto lg = log::get(log::Area::Shell))
        lg->info("add: {} path(s) -> {} new row(s)", files.size(), made.size());
    for (const auto& id : made) m_queue.status(id).state = model::JobState::Probing;
    if (!made.empty()) {
        m_sel = made.front();
        m_journal.reselect({m_sel});
    }
    // The results page shows a finished batch; new files mean the queue.
    if (m_states.state() == model::look::State::Results) { m_states.reset(); show_state(); }
    queue_repaint();
    probe_next();
}

// ── probe: one ffprobe at a time, in list order ─────────────────────────────
void Shell::probe_next() {
    if (!m_probing.empty()) return;
    std::string id;
    for (const auto& q : m_queue.ids())
        if (const auto* s = m_queue.find_status(q); s && s->state == model::JobState::Probing) { id = q; break; }
    if (id.empty()) return;
    const std::string path = m_queue.get(id)->path;
    std::string why;
    m_probing = id;
    const bool started = Runner::capture(model::ffprobe_args(path),
        [this, id](bool ok, const std::string& out, const std::string& err) { probe_done(id, ok, out, err); },
        &why);
    if (!started) {
        m_probing.clear();
        auto& st = m_queue.status(id);
        st.state = model::JobState::Unreadable;
        st.error = "ffprobe didn't start: " + why;
        queue_repaint();
    }
}

void Shell::probe_done(const std::string& id, bool ok, const std::string& out, const std::string& err) {
    m_probing.clear();
    auto& st = m_queue.status(id);
    std::string why;
    std::optional<model::MediaInfo> info;
    if (ok) info = model::parse_probe(out, &why);
    else    why = model::tail_lines(err, 4);
    // A restored Done / Failed row is probed only for its cards: its outcome
    // is history and stays.
    const bool history = st.state == model::JobState::Done || st.state == model::JobState::Failed;
    if (history) {
        if (info) { st.info = std::move(info); st.assess = model::assess(*st.info); }
    } else if (!info) {
        st.state = model::JobState::Unreadable;
        st.error = why.empty() ? "ffprobe couldn't read it." : why;
    } else {
        st.info   = std::move(info);
        st.assess = model::assess(*st.info);
        switch (st.assess.verdict) {
            case model::Verdict::Convert:
            case model::Verdict::AudioOnly: st.state = model::JobState::Waiting; break;
            case model::Verdict::Ready:     st.state = model::JobState::Ready;   break;
            case model::Verdict::Skip:      st.state = model::JobState::Skipped; break;
        }
    }
    if (auto lg = log::get(log::Area::Probe))
        lg->info("probe {}: {}", id, model::job_state_name(st.state));
    queue_repaint();
    probe_next();
}

// ── the batch ───────────────────────────────────────────────────────────────
void Shell::run_next() {
    // A row still being probed may turn out to be convertible: let it finish.
    const std::string id = m_queue.next_waiting();
    if (id.empty()) {
        if (!m_probing.empty() || !m_queue.in_state(model::JobState::Probing).empty()) {
            m_run_name.set_text("Looking at the rest...");
            Glib::signal_timeout().connect_once([this] { if (m_run_id.empty()) run_next(); }, 400);
            return;
        }
        m_run_id.clear();
        m_states.finish();
        if (auto lg = log::get(log::Area::Pump)) lg->info("batch: finished");
        paint_results();
        queue_repaint();   // saves the outcomes
        show_state();
        update_actions();
        if (m_quitting) close();
        return;
    }
    auto& st = m_queue.status(id);
    const std::string path = m_queue.get(id)->path;
    // The settings as they are NOW: a change mid-batch applies from here.
    // Replacing the original writes beside it, whatever the place says.
    const auto& set = m_settings;
    const std::string folder =
        set.place == model::Place::Folder && !set.replace_original ? set.folder : std::string{};
    if (!folder.empty()) {
        std::error_code ec;
        fs::create_directories(folder, ec);
    }
    m_out  = model::output_path(path, [](const std::string& p) {
        std::error_code ec;
        return fs::exists(p, ec);
    }, folder);
    m_part = model::part_path(m_out);
    m_progress = model::ProgressReader{};
    m_started = std::chrono::steady_clock::now();
    const auto argv = model::ffmpeg_args(path, *st.info, st.assess, model::recipe_from(set), m_part);
    std::string why;
    m_run_id = id;
    st.state = model::JobState::Running;
    m_batch.push_back(id);
    ++m_batch_at;
    // Files added mid-batch join it: the count grows with them. (This row is
    // Running already, so it is in m_batch_at, not in Waiting.)
    m_batch_total = m_batch_at + int(m_queue.in_state(model::JobState::Waiting).size());
    const bool ok = m_runner.start(argv,
        [this](const std::string& line) { pump_line(line); },
        [this](bool good, bool stopped, const std::string& err) { pump_finished(good, stopped, err); },
        &why);
    if (!ok) {
        st.state = model::JobState::Failed;
        st.error = "ffmpeg didn't start: " + why;
        m_run_id.clear();
        run_next();
        return;
    }
    m_run_batch.set_text(m_batch_total > 1
        ? std::to_string(m_batch_at) + " of " + std::to_string(m_batch_total)
        : std::string{});
    m_run_name.set_text(fs::path(path).filename().string() + "  →  " + fs::path(m_out).filename().string());
    paint_progress();
    save_queue();   // the .part on record: a crash's leftover is removed next start
    update_actions();
}

void Shell::pump_line(const std::string& line) {
    if (m_progress.feed(line)) paint_progress();
}

void Shell::pump_finished(bool ok, bool stopped, const std::string& err) {
    const std::string id = m_run_id;
    m_run_id.clear();
    auto& st = m_queue.status(id);
    st.took = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_started).count();
    std::error_code ec;
    if (ok) {
        fs::rename(m_part, m_out, ec);
        if (ec) {
            ok = false;
            st.error = "Finished, but the file couldn't be renamed from .part: " + ec.message();
        }
    }
    if (!ok) fs::remove(m_part, ec);   // never leave a half file behind

    if (stopped) {
        st.state = model::JobState::Waiting;      // it can go again
        m_batch.pop_back();
        m_just_stopped = true;
        if (auto lg = log::get(log::Area::Pump)) lg->info("stopped after {:.0f} s; .part removed", st.took);
        m_states.stop();                          // running -> start: the queue
        queue_repaint();                          // saves: the row is waiting again
        paint_start();
        show_state();
        update_actions();
        if (m_quitting) close();
        return;
    }
    if (ok) {
        st.state = model::JobState::Done;
        st.out = m_out;
        st.out_bytes = std::int64_t(fs::file_size(m_out, ec));
        st.error.clear();
        st.note.clear();
        if (m_settings.replace_original) replace_original(id);
    } else {
        st.state = model::JobState::Failed;
        if (st.error.empty()) st.error = model::tail_lines(err, 8);
        if (st.error.empty()) st.error = "ffmpeg stopped without saying why.";
    }
    if (auto lg = log::get(log::Area::Pump))
        lg->info("{} {} in {:.0f} s", id, ok ? "done" : "FAILED", st.took);
    queue_repaint();
    run_next();
}

// ── the queue across a restart (s004) ───────────────────────────────────────
// Saved after every change (queue_repaint's idle), restored once at startup:
// Done / Failed rows as they were, the rest looked at again. A .part left by
// a run that never finished (a crash, a power cut) is removed.
void Shell::restore_queue() {
    m_queue_file = Glib::build_filename(Glib::get_user_data_dir(), "vidpump", "queue.json");
    std::string note;
    const auto stale = model::load_queue(m_queue_file, m_queue, &note);
    for (const auto& part : stale) {
        std::error_code ec;
        if (fs::remove(part, ec) && !ec)
            if (auto lg = log::get(log::Area::Pump)) lg->info("removed a leftover {}", part);
    }
    if (auto lg = log::get(log::Area::App))
        lg->info("queue: {} row(s) back from {}{}", m_queue.count(), m_queue_file,
                 note.empty() ? "" : " (" + note + ")");
    if (m_queue.count()) {
        m_sel = m_queue.ids().front();
        queue_repaint();
    }
}

void Shell::save_queue() {
    if (m_queue_file.empty()) return;
    std::string err;
    if (!model::save_queue(m_queue_file, m_queue, m_run_id.empty() ? std::string{} : m_part, &err))
        if (auto lg = log::get(log::Area::App)) lg->warn("queue not saved: {}", err);
}

// A batch runs for hours while you're elsewhere: say when it's done. Clicking
// the notification brings the window back (app.show).
void Shell::notify_batch(int done, int failed, std::int64_t before, std::int64_t after) {
    auto app = get_application();
    if (!app) return;
    std::string title = done == 1 ? "1 video converted" : std::to_string(done) + " videos converted";
    if (done == 0) title = "Nothing converted";
    std::string body;
    if (failed) body = std::to_string(failed) + " failed. ";
    if (done && before > 0)
        body += model::format_size(before) + " to " + model::format_size(after) + ".";
    auto n = Gio::Notification::create(title);
    if (!body.empty()) n->set_body(body);
    n->set_default_action("app.show");
    if (failed) n->set_priority(Gio::Notification::Priority::HIGH);
    app->send_notification("batch", n);
    if (auto lg = log::get(log::Area::Shell)) lg->info("notified: {} -- {}", title, body);
}

// Replace the original (s003, a switch, off by default): the original goes to
// the Trash -- never deleted -- and the new file takes its name. Any step that
// fails leaves both files where they are and says so on the row.
void Shell::replace_original(const std::string& id) {
    auto& st = m_queue.status(id);
    const auto job = m_queue.get(id);
    if (!job) return;
    const std::string original = job->path;
    try {
        Gio::File::create_for_path(original)->trash();
    } catch (const Glib::Error& e) {
        st.note = "The original stayed: the Trash couldn't take it (" + std::string(e.what()) + ").";
        if (auto lg = log::get(log::Area::Pump)) lg->warn("trash {}: {}", original, e.what());
        return;
    }
    if (auto lg = log::get(log::Area::Pump)) lg->info("trashed {}", original);
    const std::string target = model::replace_target(original);
    std::error_code ec;
    if (fs::exists(target, ec)) {
        st.note = "The original is in the Trash; " + fs::path(target).filename().string() +
                  " is taken by another file, so the new one keeps its .h264 name.";
        return;
    }
    fs::rename(st.out, target, ec);
    if (ec) {
        st.note = "The original is in the Trash; the new file couldn't take its name: " + ec.message();
        return;
    }
    st.out = target;
    m_out  = target;
    st.note = "Replaced -- the original is in the Trash.";
}

void Shell::select(const std::string& id) {
    m_painting = true;
    m_list.unselect_all();
    for (auto* c = m_list.get_first_child(); c; c = c->get_next_sibling())
        if (auto* row = dynamic_cast<Gtk::ListBoxRow*>(c); row && std::string(row->get_name()) == id) {
            m_list.select_row(*row);
            break;
        }
    m_painting = false;
}

void Shell::update_actions() {
    if (!m_act_open) return;
    const bool running = m_states.state() == model::look::State::Running;
    const bool start   = m_states.state() == model::look::State::Start;
    const bool has_sel = !m_sel.empty() && m_queue.get(m_sel);
    const auto* sst    = has_sel ? m_queue.find_status(m_sel) : nullptr;
    const bool sel_running = sst && sst->state == model::JobState::Running;
    const bool tools_ok = m_has_aac && m_has_x264;

    m_act_open->set_enabled(true);          // adding during a batch is fine: it joins the queue
    m_act_open_folder->set_enabled(true);
    m_act_remove->set_enabled(has_sel && !sel_running);
    m_act_up->set_enabled(has_sel && !running);
    m_act_down->set_enabled(has_sel && !running);
    m_act_clear->set_enabled(!running && !m_queue.finished().empty());
    m_act_undo->set_enabled(!running && m_journal.can_undo());
    m_act_redo->set_enabled(!running && m_journal.can_redo());
    m_act_convert->set_enabled(start && tools_ok && !m_queue.next_waiting().empty());
    m_act_stop->set_enabled(m_runner.running());

    // The menu says what Undo / Redo would do.
    if (m_edit_menu) {
        m_edit_menu->remove_all();
        m_edit_menu->append(m_journal.can_undo() ? "_Undo " + m_journal.undo_label() : "_Undo", "win.undo");
        m_edit_menu->append(m_journal.can_redo() ? "_Redo " + m_journal.redo_label() : "_Redo", "win.redo");
    }
}

void Shell::show_error(const std::string& heading, const std::string& detail) {
    if (auto lg = log::get(log::Area::Shell)) lg->warn("{}: {}", heading, detail);
    auto alert = Gtk::AlertDialog::create(heading);
    alert->set_detail(detail);
    alert->show(*this);
}

}  // namespace vidpump
