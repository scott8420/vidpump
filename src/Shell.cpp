#include "Shell.hpp"
#include "AboutWindow.hpp"      // complete type for ~unique_ptr<AboutWindow>
#include "ShortcutsDialog.hpp"
#include "Log.hpp"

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
      m_results("convert.results", Gtk::Orientation::VERTICAL, 14) {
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
    build_shell();         // zone
    build_convert_page();  // zone
    build_nav();           // zone: after the pages it selects
    bind_actions();        // bindings: also wires queue <-> journal <-> UI
    paint_start();
    show_state();
    update_actions();
    check_tools();         // async: ffmpeg -encoders
    if (auto lg = log::get(log::Area::Shell)) lg->info("ready");
}

}  // namespace vidpump
