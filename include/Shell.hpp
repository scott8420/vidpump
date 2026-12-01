#pragma once
#include "widgets/Widgets.hpp"
#include "model/Look.hpp"
#include "model/Media.hpp"
#include "model/Pump.hpp"
#include "model/Queue.hpp"
#include "model/Settings.hpp"
#include "Runner.hpp"

#include <gtkmm/applicationwindow.h>
#include <gtkmm/label.h>
#include <giomm/menu.h>
#include <giomm/simpleaction.h>

#include <chrono>
#include <memory>
#include <string>
#include <vector>

// ─────────────────────────────────────────────────────────────────────────────
// Shell -- the Vidpump window, split across TUs by CATEGORY (Cairn's shape).
// The header is the index: every method's trailing tag names its file.
//
//   Zones    -- construction: window, header, the look's sidebar, the pages.
//               src/Shell_zones.cpp
//   Bindings -- the win.* actions, the drop target, the undo keys.
//               src/Shell_bindings.cpp
//   Handlers -- what a user action does (on_*).      src/Shell_handlers.cpp
//   Helpers  -- probe / pump orchestration.          src/Shell_helpers.cpp
//   Paint    -- the queue, the detail cards, progress, results.
//               src/Shell_paint.cpp
//   Glue     -- ctor + build_ui().                    src/Shell.cpp
//
// Finding things
//   "Where do files join the queue?"     -> Shell_helpers.cpp (add_paths -> model::queue::add)
//   "Where does a file get looked at?"   -> Shell_helpers.cpp (probe_next -> probe_done)
//   "Where does the batch go to the next?" -> Shell_helpers.cpp (run_next / pump_finished)
//   "Where are the rows / cards built?"  -> Shell_paint.cpp   (paint_queue / paint_detail)
//   "Where does Ctrl+Z go?"              -> Shell_bindings.cpp (the window's keys) + on_undo
//
// The Convert page is the look's three states (model::look::PageStates):
//   start    the queue empty: hero + "Add Videos" orb.  Otherwise the queue:
//            rows, a toolbar, the selected file's cards, "Convert N" orb.
//   running  "2 of 5", the file, percent, bar, speed + time left, Stop.
//   results  converted / skipped / failed, sizes, Show in Files, Back.
// ─────────────────────────────────────────────────────────────────────────────
namespace vidpump {

class AboutWindow;
class ShortcutsDialog;

class Shell : public Gtk::ApplicationWindow {
public:
    Shell();
    ~Shell() override;

    void build_ui();                                  // category: glue
    void open_paths(const std::vector<std::string>& paths);   // category: handler: from outside (argv, Open With)

private:
    // ── zones ──────────────────────────────────────────────────────────────
    void build_shell();                               // category: zone: window + header + body
    void build_nav();                                 // category: zone: the look's sidebar
    void build_convert_page();                        // category: zone: start / running / results
    void build_settings_page();                       // category: zone: s003 -- quality, place, subtitles
    Glib::RefPtr<Gio::Menu> build_menu();             // category: zone: hamburger model

    // ── bindings ───────────────────────────────────────────────────────────
    void bind_actions();                              // category: bindings: win.*, drop, undo keys

    // ── handlers ───────────────────────────────────────────────────────────
    void on_nav(const std::string& id);               // category: handler
    void on_open();                                   // category: handler: pick files -> the queue
    void on_open_folder();                            // category: handler: pick a folder -> its videos
    void on_remove();                                 // category: handler: the selected row
    void on_move_up();                                // category: handler
    void on_move_down();                              // category: handler
    void on_clear_finished();                         // category: handler
    void on_undo();                                   // category: handler
    void on_redo();                                   // category: handler
    void on_convert();                                // category: handler: the orb -- the whole batch
    void on_stop();                                   // category: handler: stop the batch
    void on_again();                                  // category: handler: results -> the queue
    void on_show_in_files();                          // category: handler
    bool on_close_request() override;                 // category: handler: running? ask first
    void on_setting_changed();                        // category: handler: any settings widget -> save
    void on_pick_folder();                            // category: handler: the output folder
    void on_dump_registry();                          // category: handler
    void on_about();                                  // category: handler
    void on_shortcuts();                              // category: handler

    // ── helpers ────────────────────────────────────────────────────────────
    void check_tools();                               // category: helper: ffmpeg / ffprobe / libx264
    void add_paths(const std::vector<std::string>& paths);   // category: helper: expand folders, add, select
    void probe_next();                                // category: helper: one ffprobe at a time
    void probe_done(const std::string& id, bool ok, const std::string& out, const std::string& err);   // category: helper
    void run_next();                                  // category: helper: the next Waiting row, or the results
    void pump_line(const std::string& line);          // category: helper
    void pump_finished(bool ok, bool stopped, const std::string& err);   // category: helper
    void restore_queue();                             // category: helper: s004 -- last run's queue back
    void save_queue();                                // category: helper: s004 -- after every change
    void notify_batch(int done, int failed, std::int64_t before, std::int64_t after);   // category: helper: s004
    void replace_original(const std::string& id);     // category: helper: s003 -- original to the Trash, take its name
    void select(const std::string& id);               // category: helper: the selection (after a repaint)
    void update_actions();                            // category: helper: grey what can't run now
    void show_error(const std::string& heading, const std::string& detail);   // category: helper

    // ── paint ──────────────────────────────────────────────────────────────
    void queue_repaint();                             // category: paint: one repaint per idle
    void paint_start();                               // category: paint: empty or the queue
    void paint_queue();                               // category: paint: the rows + the summary
    void paint_detail();                              // category: paint: the selected file's cards
    void paint_progress();                            // category: paint: the running state
    void paint_results();                             // category: paint: the batch's results
    void show_state();                                // category: paint: the stack child from m_states
    void paint_settings();                            // category: paint: widgets + words from m_settings

    // Titlebar.
    widgets::Button     m_logo_button;
    widgets::MenuButton m_menu_button;

    // Body: the look's sidebar | the pages.
    widgets::Box     m_body;
    widgets::Box     m_side;
    widgets::ListBox m_nav;
    widgets::Stack   m_pages;
    std::vector<model::look::NavEntry> m_nav_entries;
    std::string      m_tint;

    // The Convert page.
    model::look::PageStates m_states;
    widgets::Stack   m_conv;          // start / running / results
    widgets::Stack   m_start;         // empty / queue
    widgets::Label   m_q_title;       // "5 videos"
    widgets::Label   m_q_summary;     // "3 to convert · 1 ready · 1 skipped"
    widgets::ListBox m_list;
    widgets::Box     m_detail;        // the selected file's cards (rebuilt)
    widgets::Label   m_q_note;        // "Stopped -- ..." / the tools problem
    widgets::Button  m_orb;           // "Convert 3"
    widgets::Label   m_run_batch;     // "2 of 5"
    widgets::Label   m_run_name;
    widgets::Label   m_run_pct;
    widgets::ProgressBar m_run_bar;
    widgets::Label   m_run_caption;
    widgets::Box     m_results;       // rebuilt
    Gtk::Label*      m_tools_note = nullptr;   // the empty state's

    // The queue (s002). Declaration order: the store before its journal.
    model::Queue        m_queue;
    model::QueueJournal m_journal{m_queue};
    std::string         m_sel;                 // the selected row ("" = none)
    bool                m_painting = false;    // a repaint selects rows: not a user choice
    bool                m_repaint_queued = false;
    std::string         m_probing;             // the row ffprobe is looking at ("" = none)
    std::string         m_queue_file;          // s004: ~/.local/share/vidpump/queue.json

    // The settings page (s003). Not journaled -- preferences, not the
    // queue (ARC s003, call 1). Saved on every change.
    model::Settings     m_settings;
    std::string         m_settings_file;
    bool                m_painting_settings = false;
    widgets::Scale      m_set_crf;
    widgets::Label      m_set_crf_words;
    widgets::DropDown   m_set_preset;
    widgets::Label      m_set_preset_words;
    widgets::CheckButton m_set_beside, m_set_folder;
    widgets::Button     m_set_folder_pick;
    widgets::Switch     m_set_replace;
    widgets::Label      m_set_replace_words;
    widgets::CheckButton m_set_subs_keep, m_set_subs_drop;

    // The tools.
    std::string m_tools_problem;
    bool        m_has_x264 = true, m_has_aac = true;

    // The batch.
    Runner                   m_runner;
    model::ProgressReader    m_progress;
    std::string              m_run_id;          // the row converting ("" = none)
    std::string              m_out, m_part;
    std::chrono::steady_clock::time_point m_started{};
    int                      m_batch_total = 0, m_batch_at = 0;
    std::vector<std::string> m_batch;           // the rows this batch touched
    bool                     m_quitting = false;
    bool                     m_just_stopped = false;

    Glib::RefPtr<Gio::Menu> m_edit_menu;
    Glib::RefPtr<Gio::SimpleAction> m_act_open, m_act_open_folder, m_act_remove, m_act_up, m_act_down,
                                    m_act_clear, m_act_undo, m_act_redo, m_act_convert, m_act_stop;

    std::unique_ptr<AboutWindow>     m_about;
    std::unique_ptr<ShortcutsDialog> m_shortcuts;
};

}  // namespace vidpump
