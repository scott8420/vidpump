#pragma once
#include <gtkmm/application.h>

// App -- the Gtk::Application. Thin: logging in create(), the one window on
// activate, files handed in (`vidpump Movie.mkv`, Files' Open With) on open.
// (CANON: thin bootstrap -- main -> App::create() -> Shell.)
namespace vidpump {

class Shell;

class App : public Gtk::Application {
public:
    static Glib::RefPtr<App> create();

protected:
    App();
    void on_startup() override;    // accelerators, from model::shortcut_registry()
    void on_activate() override;
    void on_open(const Gio::Application::type_vec_files& files, const Glib::ustring& hint) override;

private:
    Shell& ensure_shell();         // one window, ever

    Shell* m_shell = nullptr;      // owned by the application via add_window
};

}  // namespace vidpump
