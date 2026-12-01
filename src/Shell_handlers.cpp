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

// Shell_handlers.cpp -- HANDLERS. What a user action does. The verbs on the
// Convert page ask m_states first (PageStates) and repaint only when it moved,
// so a double click on the orb can't start two runs.

namespace vidpump {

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
    if (m_runner.running() || m_probing) return;
    auto dialog = Gtk::FileDialog::create();
    dialog->set_title("Open a Video");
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
    if (!m_path.empty())
        dialog->set_initial_folder(Gio::File::create_for_path(m_path)->get_parent());
    dialog->open(*this, [this, dialog](Glib::RefPtr<Gio::AsyncResult>& r) {
        try {
            auto f = dialog->open_finish(r);
            if (f) load_file(f->get_path());
        } catch (const Glib::Error&) {
            // Cancelled: nothing to do.
        }
    });
}

void Shell::open_path(const std::string& path) {
    if (m_runner.running() || m_probing) return;
    if (m_states.state() == model::look::State::Results) { m_states.reset(); show_state(); }
    load_file(path);
}

void Shell::on_convert() {
    if (!m_info || m_runner.running()) return;
    if (m_assess.verdict != model::Verdict::Convert && m_assess.verdict != model::Verdict::AudioOnly) return;
    if (!m_states.begin()) return;
    start_pump();
}

void Shell::on_stop() {
    if (!m_runner.running()) return;
    m_run_caption.set_text("Stopping...");
    m_runner.stop();   // pump_finished does the rest
}

void Shell::on_again() {
    if (!m_states.reset()) return;
    m_path.clear();
    m_info.reset();
    paint_empty();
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
// closes only once pump_finished has removed the .part -- quitting first
// would leave ffmpeg running with nobody to clean up after it.
bool Shell::on_close_request() {
    if (!m_runner.running() || m_quitting) return false;
    auto alert = Gtk::AlertDialog::create("A conversion is running.");
    alert->set_detail("Stopping it removes the unfinished file.");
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
