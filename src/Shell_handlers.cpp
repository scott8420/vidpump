#include "Shell.hpp"
#include "AboutWindow.hpp"
#include "ShortcutsDialog.hpp"
#include "Registry.hpp"
#include "Log.hpp"

#include <gtkmm/alertdialog.h>
#include <gtkmm/filedialog.h>
#include <gtkmm/filefilter.h>
#include <gtkmm/filelauncher.h>
#include <giomm/liststore.h>

#include <cmath>

// Shell_handlers.cpp -- HANDLERS. What a user action does. Every change to
// the list goes through model::queue (the journal's one door); the page's
// state changes ask m_states first, so a double click can't start two runs.

namespace vidpump {

namespace {
bool batch_running(const model::look::PageStates& s) { return s.state() == model::look::State::Running; }
}

void Shell::on_nav(const std::string& id) {
    if (!m_pages.get_child_by_name(id)) return;
    m_pages.set_visible_child(id);
    for (const auto& e : m_nav_entries) {
        if (e.section || e.id != id) continue;
        if (!m_tint.empty()) remove_css_class("tint-" + m_tint);
        m_tint = e.tint;
        add_css_class("tint-" + m_tint);
    }
}

void Shell::on_open() {
    auto dialog = Gtk::FileDialog::create();
    dialog->set_title("Add Videos");
    auto video = Gtk::FileFilter::create();
    video->set_name("Videos");
    video->add_mime_type("video/*");
    for (const char* p : {"*.mkv", "*.mp4", "*.m4v", "*.mov", "*.avi", "*.webm", "*.ts", "*.m2ts"})
        video->add_pattern(p);
    auto all = Gtk::FileFilter::create();
    all->set_name("All files");
    all->add_pattern("*");
    auto filters = Gio::ListStore<Gtk::FileFilter>::create();
    filters->append(video);
    filters->append(all);
    dialog->set_filters(filters);
    dialog->set_default_filter(video);
    dialog->open_multiple(*this, [this, dialog](Glib::RefPtr<Gio::AsyncResult>& r) {
        try {
            std::vector<std::string> paths;
            for (const auto& f : dialog->open_multiple_finish(r))
                if (f) paths.push_back(f->get_path());
            add_paths(paths);
        } catch (const Glib::Error&) {
            // Cancelled.
        }
    });
}

void Shell::on_open_folder() {
    auto dialog = Gtk::FileDialog::create();
    dialog->set_title("Add a Folder of Videos");
    dialog->select_folder(*this, [this, dialog](Glib::RefPtr<Gio::AsyncResult>& r) {
        try {
            if (auto f = dialog->select_folder_finish(r)) add_paths({f->get_path()});
        } catch (const Glib::Error&) {
        }
    });
}

void Shell::open_paths(const std::vector<std::string>& paths) { add_paths(paths); }

void Shell::on_remove() {
    if (m_sel.empty()) return;
    const auto next = model::queue::neighbour(m_queue, m_sel);
    if (model::queue::remove(m_journal, m_queue, {m_sel})) {
        m_sel = next;
        m_journal.reselect(next.empty() ? std::vector<std::string>{} : std::vector<std::string>{next});
    }
}

void Shell::on_move_up()   { if (!m_sel.empty()) model::queue::move_up(m_journal, m_queue, m_sel); }
void Shell::on_move_down() { if (!m_sel.empty()) model::queue::move_down(m_journal, m_queue, m_sel); }

void Shell::on_clear_finished() {
    if (!model::queue::clear_finished(m_journal, m_queue)) return;
    if (!m_queue.get(m_sel)) m_sel = m_queue.count() ? m_queue.ids().front() : std::string{};
}

// Undo / redo are off during a batch: the rows under ffmpeg must stay put.
void Shell::on_undo() {
    if (batch_running(m_states)) return;
    auto r = m_journal.undo();
    if (!r.done) return;
    m_sel = r.selection.empty() ? std::string{} : r.selection.front();
    if (auto lg = log::get(log::Area::Shell)) lg->info("undid: {}", r.label);
}

void Shell::on_redo() {
    if (batch_running(m_states)) return;
    auto r = m_journal.redo();
    if (!r.done) return;
    m_sel = r.selection.empty() ? std::string{} : r.selection.front();
    if (auto lg = log::get(log::Area::Shell)) lg->info("redid: {}", r.label);
}

void Shell::on_convert() {
    if (m_runner.running() || m_queue.next_waiting().empty()) return;
    if (!m_states.begin()) return;
    if (auto app = get_application()) app->withdraw_notification("batch");
    m_batch.clear();
    m_batch_total = int(m_queue.in_state(model::JobState::Waiting).size());
    m_batch_at = 0;
    m_just_stopped = false;
    if (auto lg = log::get(log::Area::Pump)) lg->info("batch: {} video(s)", m_batch_total);
    show_state();
    run_next();
}

void Shell::on_stop() {
    if (!m_runner.running()) return;
    m_run_caption.set_text("Stopping...");
    m_runner.stop();   // pump_finished does the rest
}

void Shell::on_again() {
    if (!m_states.reset()) return;
    paint_start();
    show_state();
    update_actions();
}

void Shell::on_show_in_files() {
    if (m_out.empty()) return;
    auto launcher = Gtk::FileLauncher::create(Gio::File::create_for_path(m_out));
    launcher->open_containing_folder(*this, [launcher](Glib::RefPtr<Gio::AsyncResult>& r) {
        try { launcher->open_containing_folder_finish(r); }
        catch (const Glib::Error& e) {
            if (auto lg = log::get(log::Area::Shell)) lg->warn("show in files: {}", e.what());
        }
    });
}

// The window's X / Quit while ffmpeg runs: ask. "Stop and Quit" stops it and
// closes only once pump_finished has removed the .part.
bool Shell::on_close_request() {
    if (!m_runner.running() || m_quitting) return false;
    auto alert = Gtk::AlertDialog::create("A conversion is running.");
    alert->set_detail("Stopping it removes the unfinished file. Finished ones stay.");
    alert->set_buttons({"Keep Converting", "Stop and Quit"});
    alert->set_cancel_button(0);
    alert->set_default_button(0);
    alert->choose(*this, [this, alert](Glib::RefPtr<Gio::AsyncResult>& r) {
        int pick = 0;
        try { pick = alert->choose_finish(r); } catch (const Glib::Error&) { pick = 0; }
        if (pick != 1) return;
        m_quitting = true;
        if (m_runner.running()) on_stop();
        else close();
    });
    return true;
}

// Settings (s003). The widgets are the input; m_settings is the truth once
// sanitized; it is saved at once and the page repainted from it (so a choice
// the model refuses -- One folder with no folder -- shows as refused).
void Shell::on_setting_changed() {
    if (m_painting_settings) return;
    model::Settings s = m_settings;
    s.crf = int(std::lround(m_set_crf.get_value()));
    const auto& p = model::presets();
    if (const auto i = m_set_preset.get_selected(); i < p.size()) s.preset = p[i];
    s.place = m_set_folder.get_active() ? model::Place::Folder : model::Place::Beside;
    s.replace_original = m_set_replace.get_active();
    s.drop_image_subs = m_set_subs_drop.get_active();
    // "All in one folder" with no folder yet: ask for one, keep "beside" till then.
    const bool wants_folder = s.place == model::Place::Folder && s.folder.empty();
    s = model::sanitized(s);
    if (!(s == m_settings)) {
        m_settings = s;
        std::string err;
        if (!model::save_settings(m_settings_file, m_settings, &err))
            show_error("Settings couldn't be saved.", err);
        if (auto lg = log::get(log::Area::Shell))
            lg->info("settings: crf {} preset {} place {} replace {} drop-image-subs {}", s.crf, s.preset,
                     s.place == model::Place::Folder ? s.folder : "beside", s.replace_original, s.drop_image_subs);
    }
    paint_settings();
    if (m_queue.count()) paint_detail();
    if (wants_folder) on_pick_folder();
}

void Shell::on_pick_folder() {
    auto dialog = Gtk::FileDialog::create();
    dialog->set_title("Where Finished Videos Go");
    if (!m_settings.folder.empty()) dialog->set_initial_folder(Gio::File::create_for_path(m_settings.folder));
    dialog->select_folder(*this, [this, dialog](Glib::RefPtr<Gio::AsyncResult>& r) {
        try {
            if (auto f = dialog->select_folder_finish(r)) {
                m_settings.folder = f->get_path();
                m_settings.place = model::Place::Folder;
                std::string err;
                if (!model::save_settings(m_settings_file, m_settings, &err))
                    show_error("Settings couldn't be saved.", err);
            }
        } catch (const Glib::Error&) {
            // Cancelled: whatever was there stays.
        }
        paint_settings();
    });
}

void Shell::on_dump_registry() { registry::dump(); }

void Shell::on_about() {
    if (!m_about) m_about = std::make_unique<AboutWindow>(*this);
    m_about->present();
}

void Shell::on_shortcuts() {
    if (!m_shortcuts) m_shortcuts = std::make_unique<ShortcutsDialog>();
    m_shortcuts->show(*this);
}

}  // namespace vidpump
