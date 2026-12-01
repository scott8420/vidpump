#include "Shell.hpp"
#include "Log.hpp"

#include <gtkmm/droptarget.h>
#include <gdk/gdk.h>

// Shell_bindings.cpp -- BINDINGS. The win.* actions (keys come from
// model::shortcut_registry, wired in App) and the window's drop target.

namespace vidpump {

void Shell::bind_actions() {  // bindings
    m_act_open    = add_action("open",    sigc::mem_fun(*this, &Shell::on_open));
    m_act_convert = add_action("convert", sigc::mem_fun(*this, &Shell::on_convert));
    m_act_stop    = add_action("stop",    sigc::mem_fun(*this, &Shell::on_stop));
    add_action("again",          sigc::mem_fun(*this, &Shell::on_again));
    add_action("show-in-files",  sigc::mem_fun(*this, &Shell::on_show_in_files));
    add_action("dump-registry",  sigc::mem_fun(*this, &Shell::on_dump_registry));
    add_action("about",          sigc::mem_fun(*this, &Shell::on_about));
    add_action("shortcuts",      sigc::mem_fun(*this, &Shell::on_shortcuts));
    add_action("quit",           [this]() { close(); });

    // Drop a file anywhere on the window. GDK hands over a file LIST (Files
    // drags one or many); s001 takes the first -- the queue takes them all.
    auto drop = Gtk::DropTarget::create(GDK_TYPE_FILE_LIST, Gdk::DragAction::COPY);
    drop->signal_drop().connect(
        [this](const Glib::ValueBase& value, double, double) -> bool {
            if (m_runner.running() || m_probing) return false;
            const GValue* gv = value.gobj();
            if (!G_VALUE_HOLDS(gv, GDK_TYPE_FILE_LIST)) return false;
            auto* list = static_cast<GdkFileList*>(g_value_get_boxed(gv));
            GSList* files = list ? gdk_file_list_get_files(list) : nullptr;
            std::string path;
            if (files && files->data) {
                if (char* p = g_file_get_path(G_FILE(files->data))) { path = p; g_free(p); }
            }
            g_slist_free(files);
            if (path.empty()) return false;
            if (auto lg = log::get(log::Area::Shell)) lg->info("dropped: {}", path);
            load_file(path);
            return true;
        },
        false);
    add_controller(drop);
}

}  // namespace vidpump
