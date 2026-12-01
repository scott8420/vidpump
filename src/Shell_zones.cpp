#include "Shell.hpp"
#include "Look.hpp"
#include "Log.hpp"

#include <gtkmm/headerbar.h>
#include <gtkmm/image.h>
#include <gtkmm/scrolledwindow.h>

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

    // ── start: empty | loaded ───────────────────────────────────────────────
    {
        Gtk::Widget* outer = nullptr;
        auto* col = column(outer);
        auto* hero = Gtk::make_managed<Gtk::Image>();
        hero->set_from_icon_name("vidpump-hero-pump");
        hero->set_pixel_size(128);
        auto* title = Gtk::make_managed<Gtk::Label>("Vidpump");
        title->add_css_class("hero-title");
        auto* sub = Gtk::make_managed<Gtk::Label>(
            "Drop a video here, or open one.\nIt comes out H.264 + AAC, ready to direct-play.");
        sub->add_css_class("hero-sub");
        sub->set_justify(Gtk::Justification::CENTER);
        auto* orb = Gtk::make_managed<Gtk::Button>("Open");
        orb->add_css_class("orb");
        orb->set_halign(Gtk::Align::CENTER);
        orb->set_margin_top(10);
        orb->set_action_name("win.open");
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
        col->append(*m_tools_note);
        m_start.add(*outer, "empty");
    }
    {
        Gtk::Widget* outer = nullptr;
        auto* col = column(outer);
        m_loaded.set_halign(Gtk::Align::CENTER);
        col->append(m_loaded);
        m_start.add(*outer, "loaded");
    }
    m_start.set_transition_type(Gtk::StackTransitionType::CROSSFADE);
    m_conv.add(m_start, model::look::name(model::look::State::Start));

    // ── running ─────────────────────────────────────────────────────────────
    {
        Gtk::Widget* outer = nullptr;
        auto* col = column(outer);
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

Glib::RefPtr<Gio::Menu> Shell::build_menu() {  // zone: hamburger model
    auto menu = Gio::Menu::create();
    auto file = Gio::Menu::create();
    file->append("_Open Video...", "win.open");
    file->append("_Convert", "win.convert");
    file->append("_Stop", "win.stop");
    menu->append_section(file);
    auto general = Gio::Menu::create();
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
