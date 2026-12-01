#include "Shell.hpp"
#include "Log.hpp"

#include <gtkmm/droptarget.h>
#include <gtkmm/eventcontrollerkey.h>
#include <gdk/gdk.h>

// Shell_bindings.cpp -- BINDINGS. The win.* actions (keys come from
// model::shortcut_registry, wired in App), the drop target, the window's undo
// keys, and the queue <-> journal <-> UI wiring.

namespace vidpump {

void Shell::bind_actions() {  // bindings
    m_act_open        = add_action("open",           sigc::mem_fun(*this, &Shell::on_open));
    m_act_open_folder = add_action("open-folder",    sigc::mem_fun(*this, &Shell::on_open_folder));
    m_act_remove      = add_action("remove",         sigc::mem_fun(*this, &Shell::on_remove));
    m_act_up          = add_action("move-up",        sigc::mem_fun(*this, &Shell::on_move_up));
    m_act_down        = add_action("move-down",      sigc::mem_fun(*this, &Shell::on_move_down));
    m_act_clear       = add_action("clear-finished", sigc::mem_fun(*this, &Shell::on_clear_finished));
    m_act_undo        = add_action("undo",           sigc::mem_fun(*this, &Shell::on_undo));
    m_act_redo        = add_action("redo",           sigc::mem_fun(*this, &Shell::on_redo));
    m_act_convert     = add_action("convert",        sigc::mem_fun(*this, &Shell::on_convert));
    m_act_stop        = add_action("stop",           sigc::mem_fun(*this, &Shell::on_stop));
    add_action("again",          sigc::mem_fun(*this, &Shell::on_again));
    // Ctrl+, -- the settings page, the GNOME way (selecting the row does the rest).
    add_action("settings", [this] {
        for (auto* c = m_nav.get_first_child(); c; c = c->get_next_sibling())
            if (auto* row = dynamic_cast<Gtk::ListBoxRow*>(c); row && std::string(row->get_name()) == "nav.settings")
                m_nav.select_row(*row);
    });
    add_action("show-in-files",  sigc::mem_fun(*this, &Shell::on_show_in_files));
    add_action("dump-registry",  sigc::mem_fun(*this, &Shell::on_dump_registry));
    add_action("about",          sigc::mem_fun(*this, &Shell::on_about));
    add_action("shortcuts",      sigc::mem_fun(*this, &Shell::on_shortcuts));
    add_action("quit",           [this]() { close(); });

    // ── the queue <-> the journal <-> the UI ────────────────────────────────
    // The store asks the journal whether the door is open (the one-door
    // guard); the journal reads the selection; every change repaints once.
    m_queue.set_door([this] { return m_journal.open(); });
    m_queue.set_on_change([this] { queue_repaint(); });
    m_journal.set_selection_source([this] {
        return m_sel.empty() ? std::vector<std::string>{} : std::vector<std::string>{m_sel};
    });
    m_journal.set_on_change([this] { update_actions(); });

    m_list.signal_row_selected().connect([this](Gtk::ListBoxRow* row) {
        if (m_painting) return;
        m_sel = row ? std::string(row->get_name()) : std::string{};
        paint_detail();
        update_actions();
    });

    // ── the settings page (s003): any change saves ──────────────────────────
    m_set_crf.signal_value_changed().connect([this] { on_setting_changed(); });
    m_set_preset.property_selected().signal_changed().connect([this] { on_setting_changed(); });
    m_set_beside.signal_toggled().connect([this] { on_setting_changed(); });
    m_set_folder.signal_toggled().connect([this] { on_setting_changed(); });
    m_set_folder_pick.signal_clicked().connect(sigc::mem_fun(*this, &Shell::on_pick_folder));
    m_set_replace.property_active().signal_changed().connect([this] { on_setting_changed(); });
    m_set_subs_keep.signal_toggled().connect([this] { on_setting_changed(); });
    m_set_subs_drop.signal_toggled().connect([this] { on_setting_changed(); });

    // Drop videos or folders anywhere on the window. GDK hands over a file
    // list; folders are walked for videos (model::expand_paths).
    auto drop = Gtk::DropTarget::create(GDK_TYPE_FILE_LIST, Gdk::DragAction::COPY);
    drop->signal_drop().connect(
        [this](const Glib::ValueBase& value, double, double) -> bool {
            const GValue* gv = value.gobj();
            if (!G_VALUE_HOLDS(gv, GDK_TYPE_FILE_LIST)) return false;
            auto* list = static_cast<GdkFileList*>(g_value_get_boxed(gv));
            GSList* files = list ? gdk_file_list_get_files(list) : nullptr;
            std::vector<std::string> paths;
            for (GSList* l = files; l; l = l->next)
                if (char* p = g_file_get_path(G_FILE(l->data))) { paths.emplace_back(p); g_free(p); }
            g_slist_free(files);
            if (paths.empty()) return false;
            if (auto lg = log::get(log::Area::Shell)) lg->info("dropped {} item(s)", paths.size());
            add_paths(paths);
            return true;
        },
        false);
    add_controller(drop);

    // ── Ctrl+Z from anywhere (Cairn's undo stone) ───────────────────────────
    // Not an accelerator: the WINDOW hears it in the bubble phase, so a text
    // box (none yet, the settings page later) keeps its own. Doc-only rows in
    // the registry for that reason.
    auto keys = Gtk::EventControllerKey::create();
    keys->signal_key_pressed().connect(
        [this](guint keyval, guint, Gdk::ModifierType state) {
            const auto mods = state & (Gdk::ModifierType::CONTROL_MASK |
                                       Gdk::ModifierType::SHIFT_MASK |
                                       Gdk::ModifierType::ALT_MASK);
            const auto CTRL  = Gdk::ModifierType::CONTROL_MASK;
            const auto SHIFT = Gdk::ModifierType::SHIFT_MASK;
            const char* act = nullptr;
            if ((keyval == GDK_KEY_z || keyval == GDK_KEY_Z) && mods == CTRL)               act = "win.undo";
            else if ((keyval == GDK_KEY_z || keyval == GDK_KEY_Z) && mods == (CTRL | SHIFT)) act = "win.redo";
            else if ((keyval == GDK_KEY_y || keyval == GDK_KEY_Y) && mods == CTRL)          act = "win.redo";
            if (!act) return false;
            activate_action(act);
            return true;
        }, false);
    add_controller(keys);
}

}  // namespace vidpump
