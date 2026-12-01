#include "Shell.hpp"
#include "AboutWindow.hpp"      // complete type for ~unique_ptr<AboutWindow>
#include "ShortcutsDialog.hpp"
#include "Log.hpp"

#include <glibmm/miscutils.h>

#include <filesystem>

// Shell.cpp -- GLUE. The ctor and the ordered build_ui() pass; every other
// body lives in a category file (the index is Shell.hpp).

namespace vidpump {

Shell::Shell()
    : m_logo_button("shell.logo_button"),
      m_menu_button("shell.menu_button"),
      m_body("shell.body", Gtk::Orientation::HORIZONTAL),
      m_side("shell.side", Gtk::Orientation::VERTICAL),
      m_nav("shell.nav"),
      m_pages("shell.pages"),
      m_conv("convert.states"),
      m_start("convert.start"),
      m_q_title("convert.queue.title"),
      m_q_summary("convert.queue.summary"),
      m_list("convert.queue.list"),
      m_detail("convert.queue.detail", Gtk::Orientation::VERTICAL, 10),
      m_q_note("convert.queue.note"),
      m_orb("convert.queue.orb"),
      m_run_batch("convert.run.batch"),
      m_run_name("convert.run.name"),
      m_run_pct("convert.run.pct"),
      m_run_bar("convert.run.bar"),
      m_run_caption("convert.run.caption"),
      m_results("convert.results", Gtk::Orientation::VERTICAL, 14),
      m_set_crf("settings.crf", Gtk::Orientation::HORIZONTAL),
      m_set_crf_words("settings.crf_words"),
      m_set_preset("settings.preset"),
      m_set_preset_words("settings.preset_words"),
      m_set_beside("settings.place.beside", "Beside the original"),
      m_set_folder("settings.place.folder", "All in one folder"),
      m_set_folder_pick("settings.place.pick"),
      m_set_replace("settings.replace"),
      m_set_replace_words("settings.replace_words"),
      m_set_subs_keep("settings.subs.keep", "Keep every subtitle track"),
      m_set_subs_drop("settings.subs.drop", "Leave out image subtitles (PGS, VobSub)") {
    set_name("shell.window");
}

// ~Runner kills a running ffmpeg; the .part it leaves is removed here.
Shell::~Shell() {
    if (m_runner.running() && !m_part.empty()) {
        m_runner.stop();
        std::error_code ec;
        std::filesystem::remove(m_part, ec);
    }
}

void Shell::build_ui() {
    // Settings first: the page paints from them. The UI resolves the XDG
    // path (the seam) and hands the model a string.
    m_settings_file = Glib::build_filename(Glib::get_user_config_dir(), "vidpump", "settings.json");
    {
        std::string note;
        m_settings = model::load_settings(m_settings_file, &note);
        if (auto lg = log::get(log::Area::App))
            lg->info("settings: {}{}", m_settings_file, note.empty() ? "" : " (" + note + ")");
    }
    build_shell();         // zone
    build_convert_page();  // zone
    build_settings_page(); // zone
    build_nav();           // zone: after the pages it selects
    bind_actions();        // bindings: also wires queue <-> journal <-> UI
    restore_queue();       // s004: what was on the list last time (no undo step)
    paint_start();
    paint_settings();
    show_state();
    update_actions();
    check_tools();         // async: ffmpeg -encoders
    probe_next();          // the restored rows are looked at again
    if (auto lg = log::get(log::Area::Shell)) lg->info("ready");
}

}  // namespace vidpump
