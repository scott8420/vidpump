#pragma once
#include "widgets/Widgets.hpp"
#include "model/Look.hpp"
#include "model/Media.hpp"
#include "model/Pump.hpp"
#include "Runner.hpp"

#include <gtkmm/applicationwindow.h>
#include <gtkmm/label.h>
#include <giomm/menu.h>
#include <giomm/simpleaction.h>

#include <chrono>
#include <memory>
#include <optional>
#include <string>

// ─────────────────────────────────────────────────────────────────────────────
// Shell -- the Vidpump window, split across TUs by CATEGORY (Cairn's shape).
// The header is the index: every method's trailing tag names its file.
//
//   Zones    -- construction: window, header, the look's sidebar, the pages.
//               src/Shell_zones.cpp
//   Bindings -- the win.* actions, the drop target.  src/Shell_bindings.cpp
//   Handlers -- what a user action does (on_*).      src/Shell_handlers.cpp
//   Helpers  -- probe / pump orchestration, painting. src/Shell_helpers.cpp
//   Glue     -- ctor + build_ui().                    src/Shell.cpp
//
// Finding things
//   "Where does a file get looked at?"   -> Shell_helpers.cpp (load_file -> on probe done)
//   "Where does ffmpeg start / stop?"    -> Shell_helpers.cpp (start_pump / pump_finished)
//   "Where is the progress painted?"     -> Shell_helpers.cpp (paint_progress)
//   "Where are the cards built?"         -> Shell_helpers.cpp (paint_loaded)
//   "Where is the sidebar built?"        -> Shell_zones.cpp   (build_nav)
//
// The Convert page is the look's three states (model::look::PageStates):
//   start    nothing open: hero + "Open" orb.  A file open: its cards, the
//            verdict, a "Convert" orb.  (Two children of one inner stack.)
//   running  the percentage, a progress bar, speed + time left, Stop.
//   results  done / stopped / failed, before -> after, Show in Files, Again.
// ─────────────────────────────────────────────────────────────────────────────
namespace vidpump {

class AboutWindow;
class ShortcutsDialog;

class Shell : public Gtk::ApplicationWindow {
public:
    Shell();
    ~Shell() override;

    void build_ui();                              // category: glue
    void open_path(const std::string& path);      // category: handler: a file from outside (argv, Open With)

private:
    // ── zones ──────────────────────────────────────────────────────────────
    void build_shell();                           // category: zone: window + header + body
    void build_nav();                             // category: zone: the look's sidebar from model::look::vidpump_nav
    void build_convert_page();                    // category: zone: start / running / results
    Glib::RefPtr<Gio::Menu> build_menu();         // category: zone: hamburger model

    // ── bindings ───────────────────────────────────────────────────────────
    void bind_actions();                          // category: bindings: win.* + drop target

    // ── handlers ───────────────────────────────────────────────────────────
    void on_nav(const std::string& id);           // category: handler: sidebar row -> page + tint
    void on_open();                               // category: handler: the file dialog
    void on_convert();                            // category: handler: the orb (file open, convertible)
    void on_stop();                               // category: handler: Stop -- kill, delete the .part
    void on_again();                              // category: handler: results -> start (keeps nothing)
    void on_show_in_files();                      // category: handler: the finished file's folder
    bool on_close_request() override;             // category: handler: running? ask first
    void on_dump_registry();                      // category: handler
    void on_about();                              // category: handler
    void on_shortcuts();                          // category: handler

    // ── helpers ────────────────────────────────────────────────────────────
    void check_tools();                           // category: helper: ffmpeg / ffprobe / libx264 present?
    void load_file(const std::string& path);      // category: helper: ffprobe it (async)
    void probe_done(const std::string& path, bool ok, const std::string& out, const std::string& err);   // category: helper
    void start_pump();                            // category: helper: the .part, the argv, the Runner
    void pump_line(const std::string& line);      // category: helper: -progress lines -> repaint
    void pump_finished(bool ok, bool stopped, const std::string& err);   // category: helper: rename / delete, results
    void paint_empty();                           // category: helper: start state, nothing open
    void paint_loaded();                          // category: helper: start state, the file's cards
    void paint_progress();                        // category: helper: the running state
    void paint_results();                         // category: helper: the results state
    void show_state();                            // category: helper: the stack child from m_states
    void update_actions();                        // category: helper: grey Open / Convert / Stop
    void show_error(const std::string& heading, const std::string& detail);   // category: helper

    // Titlebar.
    widgets::Button     m_logo_button;
    widgets::MenuButton m_menu_button;

    // Body: the look's sidebar | the pages.
    widgets::Box     m_body;          // horizontal
    widgets::Box     m_side;          // vertical: brand + list (.sidebar-pane)
    widgets::ListBox m_nav;
    widgets::Stack   m_pages;
    std::vector<model::look::NavEntry> m_nav_entries;
    std::string      m_tint;          // the window's current .tint-<name>

    // The Convert page.
    model::look::PageStates m_states;
    widgets::Stack   m_conv;          // start / running / results
    widgets::Stack   m_start;         // empty / loaded
    widgets::Box     m_loaded;        // rebuilt by paint_loaded
    widgets::Label   m_run_pct;
    widgets::Label   m_run_name;
    widgets::ProgressBar m_run_bar;
    widgets::Label   m_run_caption;
    widgets::Box     m_results;       // rebuilt by paint_results
    Gtk::Label*      m_tools_note = nullptr;   // the empty state: "ffmpeg is missing ..."

    // What's open, and the run.
    std::string                    m_path;          // "" = nothing open
    std::optional<model::MediaInfo> m_info;
    model::Assessment              m_assess;
    bool                           m_probing = false;
    std::string                    m_tools_problem; // "" = ffmpeg, ffprobe, libx264 all there
    bool                           m_has_x264 = true, m_has_aac = true;   // until check_tools says otherwise
    Runner                         m_runner;
    model::ProgressReader          m_progress;
    std::string                    m_out, m_part;
    std::chrono::steady_clock::time_point m_started{};
    double                         m_took = 0;      // seconds, for results
    enum class Outcome { Done, Stopped, Failed } m_outcome = Outcome::Done;
    std::string                    m_fail_text;

    Glib::RefPtr<Gio::SimpleAction> m_act_open, m_act_convert, m_act_stop;
    bool m_quitting = false;
    bool m_just_stopped = false;   // the loaded page says so once

    std::unique_ptr<AboutWindow>     m_about;
    std::unique_ptr<ShortcutsDialog> m_shortcuts;
};

}  // namespace vidpump
