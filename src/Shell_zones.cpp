#include "Shell.hpp"
#include "Look.hpp"
#include "Log.hpp"

#include <gtkmm/headerbar.h>
#include <gtkmm/image.h>
#include <gtkmm/scrolledwindow.h>
#include <gtkmm/stringlist.h>

// Shell_zones.cpp -- ZONES. The window, the header, the look's sidebar, and the
// Convert page's three states. Contents that change are painted by helpers.

namespace vidpump {

namespace {
// A centred column for a page state, in a scroller (a long file's notes and
// a small window must not push the orb off the bottom).
Gtk::Box* column(Gtk::Widget*& outer) {
    auto* box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 14);
    box->set_halign(Gtk::Align::CENTER);
    box->set_valign(Gtk::Align::CENTER);
    box->set_margin(32);
    auto* sc = Gtk::make_managed<Gtk::ScrolledWindow>();
    sc->set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    sc->set_child(*box);
    sc->set_hexpand(true);
    sc->set_vexpand(true);
    outer = sc;
    return box;
}
}  // namespace

void Shell::build_shell() {  // zone: window + header + body
    set_title("Vidpump");
    set_default_size(900, 640);
    if (look::enabled()) add_css_class("look");

    auto header = Gtk::make_managed<Gtk::HeaderBar>();
    m_logo_button.set_icon_name("vidpump-logo-symbolic");
    m_logo_button.set_has_frame(false);
    m_logo_button.set_tooltip_text("About Vidpump");
    m_logo_button.set_action_name("win.about");
    header->pack_start(m_logo_button);
    m_menu_button.set_icon_name("open-menu-symbolic");
    m_menu_button.set_menu_model(build_menu());
    header->pack_end(m_menu_button);
    set_titlebar(*header);

    m_side.add_css_class("sidebar-pane");
    m_side.set_size_request(190, -1);
    auto* brand = Gtk::make_managed<Gtk::Label>("Vidpump");
    brand->add_css_class("sidebar-brand");
    brand->set_xalign(0.0f);
    m_side.append(*brand);
    m_nav.set_selection_mode(Gtk::SelectionMode::SINGLE);
    m_nav.set_vexpand(true);
    m_side.append(m_nav);

    m_pages.set_hexpand(true);
    m_pages.set_vexpand(true);
    m_pages.set_transition_type(Gtk::StackTransitionType::CROSSFADE);

    m_body.append(m_side);
    m_body.append(m_pages);
    set_child(m_body);
}

// The sidebar as data (model::look::vidpump_nav): section headers are rows
// that can't be selected; an item row is icon + title, and selecting it shows
// the page of the same id and tints the window.
void Shell::build_nav() {  // zone
    m_nav_entries = model::look::vidpump_nav();
    Gtk::ListBoxRow* first = nullptr;
    for (const auto& e : m_nav_entries) {
        auto* row = Gtk::make_managed<Gtk::ListBoxRow>();
        if (e.section) {
            auto* l = Gtk::make_managed<Gtk::Label>(e.title);
            l->add_css_class("sidebar-section");
            l->set_xalign(0.0f);
            row->set_child(*l);
            row->set_selectable(false);
            row->set_activatable(false);
            row->add_css_class("section-row");
        } else {
            auto* box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 10);
            auto* icon = Gtk::make_managed<Gtk::Image>();
            icon->set_from_icon_name(e.icon);
            auto* l = Gtk::make_managed<Gtk::Label>(e.title);
            l->set_xalign(0.0f);
            box->append(*icon);
            box->append(*l);
            row->set_child(*box);
            row->set_name("nav." + e.id);
            if (!first) first = row;
        }
        m_nav.append(*row);
    }
    m_nav.signal_row_selected().connect([this](Gtk::ListBoxRow* row) {
        if (!row) return;
        const std::string n = row->get_name();
        if (n.rfind("nav.", 0) == 0) on_nav(n.substr(4));
    });
    if (first) m_nav.select_row(*first);
}

void Shell::build_convert_page() {  // zone: start / running / results
    m_conv.set_transition_type(Gtk::StackTransitionType::CROSSFADE);
    m_conv.set_transition_duration(180);

    // ── start, empty: the hero ──────────────────────────────────────────────
    {
        Gtk::Widget* outer = nullptr;
        auto* col = column(outer);
        auto* hero = Gtk::make_managed<Gtk::Image>();
        hero->set_from_icon_name("vidpump-hero-pump");
        hero->set_pixel_size(128);
        auto* title = Gtk::make_managed<Gtk::Label>("Vidpump");
        title->add_css_class("hero-title");
        auto* sub = Gtk::make_managed<Gtk::Label>(
            "Drop videos or a folder here, or add them.\n"
            "They come out H.264 + AAC, ready to direct-play.");
        sub->add_css_class("hero-sub");
        sub->set_justify(Gtk::Justification::CENTER);
        auto* orb = Gtk::make_managed<Gtk::Button>("Add");
        orb->add_css_class("orb");
        orb->set_halign(Gtk::Align::CENTER);
        orb->set_margin_top(10);
        orb->set_tooltip_text("Add videos (Ctrl+O)");
        orb->set_action_name("win.open");
        auto* folder = Gtk::make_managed<Gtk::Button>("Add a Folder...");
        folder->add_css_class("ghost");
        folder->set_halign(Gtk::Align::CENTER);
        folder->set_action_name("win.open-folder");
        m_tools_note = Gtk::make_managed<Gtk::Label>();
        m_tools_note->add_css_class("note");
        m_tools_note->set_wrap(true);
        m_tools_note->set_max_width_chars(60);
        m_tools_note->set_justify(Gtk::Justification::CENTER);
        m_tools_note->set_selectable(true);
        m_tools_note->set_visible(false);
        col->append(*hero);
        col->append(*title);
        col->append(*sub);
        col->append(*orb);
        col->append(*folder);
        col->append(*m_tools_note);
        m_start.add(*outer, "empty");
    }

    // ── start, the queue ────────────────────────────────────────────────────
    {
        auto* page = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 10);
        page->set_margin_start(28);
        page->set_margin_end(28);
        page->set_margin_top(16);
        page->set_margin_bottom(20);

        auto* head = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 12);
        auto* titles = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 2);
        titles->set_hexpand(true);
        m_q_title.add_css_class("hero-title");
        m_q_title.set_xalign(0.0f);
        m_q_summary.add_css_class("hero-caption");
        m_q_summary.set_xalign(0.0f);
        titles->append(m_q_title);
        titles->append(m_q_summary);
        head->append(*titles);
        m_orb.set_label("Convert");
        m_orb.add_css_class("orb");
        m_orb.set_valign(Gtk::Align::CENTER);
        m_orb.set_action_name("win.convert");
        m_orb.set_tooltip_text("Convert every waiting video (Ctrl+Enter)");
        head->append(m_orb);
        page->append(*head);

        // The toolbar: small quiet buttons, each a win.* action (so they grey
        // with the action).
        auto* tools = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 6);
        auto tool = [&](const char* label, const char* action, const char* tip) {
            auto* b = Gtk::make_managed<Gtk::Button>(label);
            b->add_css_class("ghost");
            b->add_css_class("small");
            b->set_action_name(action);
            b->set_tooltip_text(tip);
            tools->append(*b);
        };
        tool("Add...",          "win.open",          "Add videos (Ctrl+O)");
        tool("Add Folder...",   "win.open-folder",   "Add every video in a folder (Ctrl+Shift+O)");
        tool("Remove",          "win.remove",        "Remove the selected video (Delete)");
        tool("↑",          "win.move-up",       "Move up (Alt+Up)");
        tool("↓",          "win.move-down",     "Move down (Alt+Down)");
        tool("Clear Finished",  "win.clear-finished","Take done, ready and skipped videos off the list");
        page->append(*tools);

        auto* sc = Gtk::make_managed<Gtk::ScrolledWindow>();
        sc->set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
        sc->set_vexpand(true);
        sc->set_min_content_height(150);
        sc->add_css_class("detail");
        m_list.set_selection_mode(Gtk::SelectionMode::SINGLE);
        m_list.add_css_class("queue-list");
        sc->set_child(m_list);
        page->append(*sc);

        m_q_note.add_css_class("note");
        m_q_note.set_wrap(true);
        m_q_note.set_xalign(0.0f);
        m_q_note.set_selectable(true);
        m_q_note.set_visible(false);
        page->append(m_q_note);

        m_detail.set_vexpand(false);
        page->append(m_detail);
        m_start.add(*page, "queue");
    }
    m_start.set_transition_type(Gtk::StackTransitionType::CROSSFADE);
    m_conv.add(m_start, model::look::name(model::look::State::Start));

    // ── running ─────────────────────────────────────────────────────────────
    {
        Gtk::Widget* outer = nullptr;
        auto* col = column(outer);
        m_run_batch.add_css_class("hero-caption");
        m_run_name.add_css_class("hero-sub");
        m_run_name.set_ellipsize(Pango::EllipsizeMode::MIDDLE);
        m_run_name.set_max_width_chars(50);
        m_run_pct.add_css_class("hero-big");
        m_run_bar.set_size_request(440, -1);
        m_run_bar.add_css_class("pump-bar");
        m_run_caption.add_css_class("hero-caption");
        auto* stop = Gtk::make_managed<Gtk::Button>("Stop");
        stop->add_css_class("ghost");
        stop->set_halign(Gtk::Align::CENTER);
        stop->set_margin_top(14);
        stop->set_action_name("win.stop");
        stop->set_tooltip_text("Stop the batch -- the unfinished file is removed (Ctrl+.)");
        col->append(m_run_batch);
        col->append(m_run_name);
        col->append(m_run_pct);
        col->append(m_run_bar);
        col->append(m_run_caption);
        col->append(*stop);
        m_conv.add(*outer, model::look::name(model::look::State::Running));
    }

    // ── results ─────────────────────────────────────────────────────────────
    {
        Gtk::Widget* outer = nullptr;
        auto* col = column(outer);
        m_results.set_halign(Gtk::Align::CENTER);
        col->append(m_results);
        m_conv.add(*outer, model::look::name(model::look::State::Results));
    }

    m_pages.add(m_conv, "convert");
}

// The Settings page (s003): four cards, each a group of choices. Every widget
// calls on_setting_changed (wired in bind_actions), which saves at once.
void Shell::build_settings_page() {  // zone
    Gtk::Widget* outer = nullptr;
    auto* col = column(outer);
    col->set_valign(Gtk::Align::START);
    col->set_size_request(600, -1);

    auto* title = Gtk::make_managed<Gtk::Label>("Settings");
    title->add_css_class("hero-title");
    title->set_xalign(0.0f);
    col->append(*title);

    auto section = [&](const char* heading, const char* sub) {
        auto* c = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 8);
        c->add_css_class("card");
        auto* h = Gtk::make_managed<Gtk::Label>(heading);
        h->add_css_class("card-title");
        h->set_xalign(0.0f);
        c->append(*h);
        if (sub) {
            auto* s = Gtk::make_managed<Gtk::Label>(sub);
            s->add_css_class("card-sub");
            s->set_xalign(0.0f);
            s->set_wrap(true);
            c->append(*s);
        }
        col->append(*c);
        return c;
    };

    {
        auto* c = section("Quality", "Lower numbers look better and make bigger files.");
        m_set_crf.set_range(model::kCrfMin, model::kCrfMax);
        m_set_crf.set_increments(1, 2);
        m_set_crf.set_digits(0);
        m_set_crf.set_round_digits(0);
        m_set_crf.set_draw_value(true);
        m_set_crf.set_value_pos(Gtk::PositionType::LEFT);
        m_set_crf.set_hexpand(true);
        for (int mark : {18, 20, 23})
            m_set_crf.add_mark(mark, Gtk::PositionType::BOTTOM, std::to_string(mark));
        m_set_crf_words.add_css_class("dim");
        m_set_crf_words.set_xalign(0.0f);
        c->append(m_set_crf);
        c->append(m_set_crf_words);
    }
    {
        auto* c = section("Speed", "How hard the encoder works. Slower is smaller at the same quality.");
        std::vector<Glib::ustring> names(model::presets().begin(), model::presets().end());
        m_set_preset.set_model(Gtk::StringList::create(names));
        m_set_preset.set_halign(Gtk::Align::START);
        m_set_preset_words.add_css_class("dim");
        m_set_preset_words.set_xalign(0.0f);
        c->append(m_set_preset);
        c->append(m_set_preset_words);
    }
    {
        auto* c = section("Where finished files go", nullptr);
        m_set_folder.set_group(m_set_beside);
        auto* folder_row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 10);
        folder_row->append(m_set_folder);
        m_set_folder_pick.add_css_class("ghost");
        m_set_folder_pick.add_css_class("small");
        m_set_folder_pick.set_tooltip_text("Choose the folder");
        folder_row->append(m_set_folder_pick);
        c->append(m_set_beside);
        c->append(*folder_row);

        auto* rep = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 10);
        rep->set_margin_top(8);
        auto* rl = Gtk::make_managed<Gtk::Label>("Replace the original");
        rl->set_xalign(0.0f);
        rl->set_hexpand(true);
        rep->append(*rl);
        m_set_replace.set_valign(Gtk::Align::CENTER);
        rep->append(m_set_replace);
        c->append(*rep);
        m_set_replace_words.add_css_class("dim");
        m_set_replace_words.set_xalign(0.0f);
        m_set_replace_words.set_wrap(true);
        c->append(m_set_replace_words);
    }
    {
        auto* c = section("Subtitles",
                          "A browser that shows image subtitles makes the server burn them into the "
                          "picture -- the same slowdown as HEVC.");
        m_set_subs_drop.set_group(m_set_subs_keep);
        c->append(m_set_subs_keep);
        c->append(m_set_subs_drop);
    }
    auto* foot = Gtk::make_managed<Gtk::Label>(
        "Changes apply from the next file converted. Saved as you go.");
    foot->add_css_class("dim");
    foot->set_xalign(0.0f);
    col->append(*foot);

    m_pages.add(*outer, "settings");
}

Glib::RefPtr<Gio::Menu> Shell::build_menu() {  // zone: hamburger model
    auto menu = Gio::Menu::create();
    // Edit: Undo / Redo, re-labelled live by update_actions ("Undo Add 3 Videos").
    m_edit_menu = Gio::Menu::create();
    m_edit_menu->append("_Undo", "win.undo");
    m_edit_menu->append("_Redo", "win.redo");
    menu->append_section(m_edit_menu);
    auto queue = Gio::Menu::create();
    queue->append("_Add Videos...", "win.open");
    queue->append("Add a _Folder...", "win.open-folder");
    queue->append("_Remove", "win.remove");
    queue->append("Clear _Finished", "win.clear-finished");
    menu->append_section(queue);
    auto run = Gio::Menu::create();
    run->append("_Convert", "win.convert");
    run->append("_Stop", "win.stop");
    menu->append_section(run);
    auto general = Gio::Menu::create();
    general->append("_Settings", "win.settings");
    general->append("_Keyboard Shortcuts", "win.shortcuts");
    general->append("_About Vidpump", "win.about");
    general->append("_Quit", "win.quit");
    menu->append_section(general);
    auto diag = Gio::Menu::create();
    diag->append("_Dump Widget Registry", "win.dump-registry");
    menu->append_section(diag);
    return menu;
}

}  // namespace vidpump
