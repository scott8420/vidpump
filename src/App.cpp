#include "App.hpp"
#include "Shell.hpp"
#include "Appearance.hpp"
#include "Css.hpp"
#include "Look.hpp"
#include "Log.hpp"
#include "model/Shortcuts.hpp"

#include <gdkmm/display.h>
#include <gtkmm/cssprovider.h>
#include <gtkmm/icontheme.h>
#include <gtkmm/stylecontext.h>

#include <vector>

// The resource bundle (resources/vidpump.gresource.xml -> vidpump-resources.c,
// compiled as C, so its getter has C linkage). docs/resources-and-dialog-lifetime.md
extern "C" GResource* vidpump_resources_get_resource(void);

namespace vidpump {

Glib::RefPtr<App> App::create() {
    log::init();
    return Glib::make_refptr_for_instance(new App());
}

// HANDLES_OPEN: `vidpump Movie.mkv` and Files' "Open With Vidpump" arrive in
// on_open -- at the running Vidpump if there is one.
App::App() : Gtk::Application("io.github.scott8420.Vidpump", Gio::Application::Flags::HANDLES_OPEN) {}

// The SHORTCUT-REGISTRY paradigm: keys wired from the same list the
// shortcuts window renders, so a key and its advertised row can't drift.
void App::on_startup() {
    Gtk::Application::on_startup();
    // The batch notification's click (s004): bring the window back.
    add_action("show", [this] { ensure_shell().present(); });
    for (const auto& s : model::shortcut_registry()) {
        if (s.action.empty() || s.accels.empty()) continue;
        std::vector<Glib::ustring> accels(s.accels.begin(), s.accels.end());
        set_accels_for_action(s.action, accels);
    }
}

void App::on_activate() { ensure_shell().present(); }

void App::on_open(const Gio::Application::type_vec_files& files, const Glib::ustring&) {
    Shell& s = ensure_shell();
    s.present();
    // Every file (or folder) joins the queue, one undo step.
    std::vector<std::string> paths;
    for (const auto& f : files)
        if (auto p = f->get_path(); !p.empty()) paths.push_back(p);
    s.open_paths(paths);
}

Shell& App::ensure_shell() {
    if (m_shell) {
        if (!m_shell->get_application()) add_window(*m_shell);
        return *m_shell;
    }
    // The look is dark, always (it asks GTK for dark itself); without it,
    // follow the desktop. Before any window, so nothing starts light and
    // repaints.
    if (look::enabled()) look::install();
    else                 appearance::follow_system();

    g_resources_register(vidpump_resources_get_resource());
    if (auto display = Gdk::Display::get_default()) {
        auto css = Gtk::CssProvider::create();
        css->load_from_data(VIDPUMP_CSS);
        Gtk::StyleContext::add_provider_for_display(display, css,
                                                    GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
        // GTK appends scalable/apps/ itself.
        Gtk::IconTheme::get_for_display(display)->add_resource_path("/io/github/scott8420/Vidpump/icons");
    }

    m_shell = new Shell();
    add_window(*m_shell);
    m_shell->build_ui();
    if (auto lg = log::get(log::Area::App)) lg->info("Vidpump window built");
    return *m_shell;
}

}  // namespace vidpump
