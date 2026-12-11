// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/library_screen.hpp"

#include "settings/settings_store.hpp"
#include "ui/theme/home_tokens.hpp"
#include "ui/theme/search_tokens.hpp"
#include "ui/theme/theme.hpp"
#include "ui/widgets/glass.hpp"
#include "ui/widgets/icons.hpp"
#include "ui/widgets/morph_dropdown.hpp"
#include "ui/widgets/pill_button.hpp"
#include "ui/widgets/poster_card.hpp"
#include "ui/widgets/top_bar.hpp"

#include "wnk/ui/ui.hpp"

#include <algorithm>
#include <cmath>

namespace csweb::ui {

using namespace wnk::ui;

namespace {
constexpr int kColumns = 6;
constexpr float kSortWindowW = 400.0f;
constexpr float kSortWindowH = 330.0f;  // ~5 rows visible at 60px/row + 14px padding, scrolls for 6+ options
constexpr float kSortRowH = 60.0f;
constexpr float kSortPadY = 14.0f;
constexpr float kSortPadX = 12.0f;

std::vector<std::string> tab_titles(const library::Library &lib) {
    std::vector<std::string> out;
    for (library::WatchType t : library::watch_types()) {
        const size_t n = lib.bookmarks(t).size();
        out.push_back(std::string(library::watch_type_label(t)) + (n ? "  " + std::to_string(n) : std::string()));
    }
    return out;
}

const char *sorting_icon(library::ListSorting s) {
    switch (s) {
        case library::ListSorting::AlphabeticalA: return "sort-az";
        case library::ListSorting::AlphabeticalZ: return "sort-za";
        case library::ListSorting::UpdatedNew:
        case library::ListSorting::UpdatedOld: return "clock";
        case library::ListSorting::ReleaseDateNew:
        case library::ListSorting::ReleaseDateOld: return "calendar";
        case library::ListSorting::RatingHigh:
        case library::ListSorting::RatingLow: return "star";
        case library::ListSorting::Query: return "sort-az";
    }
    return "sort-az";
}
}  // namespace

// ====================================================================================================
// LibraryTabs: bright white labels with subtle shadow, sliding off-white (#F2F3F5) underline,
// and NavBar active-item frosted pill (theme::kSurfaceRaised) on hover/focus (200ms).
// ====================================================================================================
class LibraryTabs : public Row {
 public:
    using Handler = std::function<void(Ui &, int)>;

    LibraryTabs(std::vector<std::string> titles, int selected, Handler on_select)
        : Row(8), selected_(selected), on_select_(std::move(on_select)) {
        set_focus_scope(false, true);
        set_align(Align::Start, Align::Center);
        for (size_t i = 0; i < titles.size(); ++i) {
            auto &t = add<Tab>(*this, static_cast<int>(i), std::move(titles[i]));
            t.name = "tab" + std::to_string(i);
            tabs_.push_back(&t);
        }
        selected_ = tabs_.empty() ? -1 : std::clamp(selected, 0, static_cast<int>(tabs_.size()) - 1);
    }

    size_t count() const { return tabs_.size(); }
    int selected() const { return selected_; }
    View &tab(size_t i) { return *tabs_.at(i); }

    void set_tab_text(size_t i, std::string text) {
        if (i < tabs_.size()) tabs_[i]->set_text(std::move(text));
    }

    void select(Ui &ui, int index) {
        if (index == selected_) return;
        selected_ = index;
        if (on_select_) {
            Handler h = on_select_;
            h(ui, index);
        }
    }

 protected:
    void update(Ui &ui, float dt) override {
        Row::update(ui, dt);
        if (selected_ < 0 || static_cast<size_t>(selected_) >= tabs_.size()) return;
        const Tab *sel = tabs_[static_cast<size_t>(selected_)];
        const wnk::Rect f = sel->frame();
        if (f.w <= 0.0f) return;
        const wnk::render::TextStyle ts{ui.theme().bold, ui.theme().text_size, theme::kText};
        const float tw = ui.renderer().measure_text(ts, sel->text());
        const float tx = f.cx() - tw * 0.5f;
        if (!underline_init_) {
            underline_init_ = true;
            underline_x_ = tx;
            underline_w_ = tw;
        } else {
            const float k = std::min(1.0f, dt / 0.12f);
            underline_x_ += (tx - underline_x_) * k;
            underline_w_ += (tw - underline_w_) * k;
        }
    }

    void draw_over(Ui &ui) override {
        Row::draw_over(ui);
        if (!underline_init_ || selected_ < 0 || static_cast<size_t>(selected_) >= tabs_.size()) return;
        const wnk::Rect f = tabs_[static_cast<size_t>(selected_)]->frame();
        auto &r = ui.renderer();
        const float uy = f.bottom() - 6.0f;
        // Subtle shadow (0 1px 4px rgba(0,0,0,0.3)) + off-white (#F2F3F5) underline
        r.fill_rect({underline_x_, uy + 1.5f, underline_w_, 4.0f}, ui.fade(theme::Color::hex(0x0000004D)), 2.0f);
        r.fill_rect({underline_x_, uy, underline_w_, 4.0f}, ui.fade(theme::Color::hex(0xF2F3F5FF)), 2.0f);
    }

 private:
    class Tab : public Button {
     public:
        Tab(LibraryTabs &owner, int index, std::string title)
            : Button(std::move(title)), owner_(owner), index_(index) {
            set_focus_ring(false);
            set_padding({22.0f, 12.0f, 22.0f, 14.0f});
        }

     protected:
        wnk::Size measure_content(Ui &ui, wnk::Size) override {
            const wnk::render::TextStyle ts{ui.theme().bold, ui.theme().text_size, theme::kText};
            return {ui.renderer().measure_text(ts, text()), ui.renderer().line_height(ts)};
        }

        bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
            if (e.action == wnk::input::Action::Confirm && e.phase == wnk::input::Phase::Press) {
                owner_.select(ui, index_);
                return true;
            }
            return false;
        }

        void on_focus_changed(Ui &ui, bool focused) override {
            Button::on_focus_changed(ui, focused);
            if (!focused || ui.focus_source() == FocusSource::Pointer) return;
            View *from = ui.previous_focus();
            const bool from_inside = from != nullptr && owner_.is_ancestor_of(from);
            if (!from_inside && index_ != owner_.selected() && owner_.selected() >= 0) {
                ui.focus(owner_.tabs_[static_cast<size_t>(owner_.selected())]);
                return;
            }
            owner_.select(ui, index_);
        }

        void update(Ui &ui, float dt) override {
            Button::update(ui, dt);
            const float target = ui.is_focused(this) ? 1.0f : 0.0f;
            hover_t_ += (target - hover_t_) * std::min(1.0f, dt / 0.20f);
        }

        void draw(Ui &ui) override {
            auto &r = ui.renderer();
            const wnk::Rect f = frame();
            if (hover_t_ > 0.005f) {
                r.fill_rect(f, ui.fade(theme::kSurfaceRaised.with_alpha(theme::kSurfaceRaised.a * hover_t_)),
                            f.h * 0.5f);
            }
            const wnk::render::TextStyle sh{ui.theme().bold, ui.theme().text_size,
                                            ui.fade(theme::Color::hex(0x00000059))};
            const wnk::render::TextStyle fg{ui.theme().bold, ui.theme().text_size, ui.fade(theme::kText)};
            const float w = r.measure_text(fg, text());
            const float lh = r.line_height(fg);
            const float tx = f.cx() - w * 0.5f;
            const float ty = f.y + (f.h - lh) * 0.5f + r.ascent(fg);
            r.draw_text(sh, {tx, ty + 1.5f}, text());
            r.draw_text(fg, {tx, ty}, text());
        }

     private:
        LibraryTabs &owner_;
        int index_;
        float hover_t_ = 0.0f;
    };

    std::vector<Tab *> tabs_;
    int selected_ = 0;
    Handler on_select_;
    bool underline_init_ = false;
    float underline_x_ = 0.0f;
    float underline_w_ = 0.0f;
};

// ====================================================================================================
// ShadowLabel: bright white text with subtle depth shadow (0 1px 3px rgba(0,0,0,0.35))
// ====================================================================================================
class ShadowLabel : public View {
 public:
    explicit ShadowLabel(std::string text = {}) : text_(std::move(text)) { set_width(Dim::fill()); }

    void set_text(std::string text) {
        if (text_ == text) return;
        text_ = std::move(text);
        invalidate();
    }

 protected:
    wnk::Size measure_content(Ui &ui, wnk::Size available) override {
        if (text_.empty()) return {0.0f, 0.0f};
        const wnk::render::TextStyle ts{ui.theme().regular, theme::kLabel, theme::kText};
        const float w = available.w > 0.0f ? available.w : 1200.0f;
        const auto lines = Label::wrap(ui.renderer(), ts, text_, w, 2);
        return {w, static_cast<float>(std::max<size_t>(1, lines.size())) * ui.renderer().line_height(ts)};
    }

    void draw(Ui &ui) override {
        if (text_.empty()) return;
        auto &r = ui.renderer();
        const wnk::Rect f = frame();
        const wnk::render::TextStyle sh{ui.theme().regular, theme::kLabel, ui.fade(theme::Color::hex(0x00000059))};
        const wnk::render::TextStyle fg{ui.theme().regular, theme::kLabel, ui.fade(theme::kText)};
        const auto lines = Label::wrap(r, fg, text_, f.w, 2);
        const float lh = r.line_height(fg);
        float y = f.y + r.ascent(fg);
        for (const auto &line : lines) {
            r.draw_text(sh, {f.x, y + 1.5f}, line);
            r.draw_text(fg, {f.x, y}, line);
            y += lh;
        }
    }

 private:
    std::string text_;
};

// ====================================================================================================
// SortButton: reuses PillButton + set_panel_frost(true) (same as Source pill), adding a right chevron
// ====================================================================================================
class SortButton : public PillButton {
 public:
    explicit SortButton(ClickHandler on_click)
        : PillButton("", "sort-az", PillButton::Style::Glass, std::move(on_click), 60.0f) {
        set_panel_frost(true);
        chev_light_ = &add<IconView>(icon_url("chevron-down"));
        chev_dark_ = &add<IconView>(icon_url("chevron-down", true));
        chev_dark_->set_visible(false);
    }

 protected:
    wnk::Size measure_content(Ui &ui, wnk::Size available) override {
        const wnk::Size base = PillButton::measure_content(ui, available);
        return {base.w + 26.0f, base.h};
    }

    void layout_content(Ui &ui, const wnk::Rect &content) override {
        PillButton::layout_content(ui, content);
        const float pad = 60.0f * 0.47f;
        const float csz = 18.0f;
        const wnk::Rect cr{content.right() - pad - csz + 8.0f, content.y + (content.h - csz) * 0.5f, csz, csz};
        chev_light_->layout(ui, cr);
        chev_dark_->layout(ui, cr);
    }

    void update(Ui &ui, float dt) override {
        PillButton::update(ui, dt);
        const bool dark = ui.is_focused(this);
        if (dark != chev_dark_shown_) {
            chev_dark_shown_ = dark;
            chev_light_->set_visible(!dark);
            chev_dark_->set_visible(dark);
        }
    }

 private:
    IconView *chev_light_ = nullptr;
    IconView *chev_dark_ = nullptr;
    bool chev_dark_shown_ = false;
};

// ====================================================================================================
// SortDropdown: MorphDropdown specialization for Library sorting
// ====================================================================================================
class SortDropdown : public MorphDropdown {
 public:
    using SelectHandler = std::function<void(Ui &, library::ListSorting)>;

    SortDropdown(SortButton &anchor, SelectHandler on_select)
        : MorphDropdown(anchor, home_tokens::kTileRadius), on_select_(std::move(on_select)) {
        list_ = &body().add<ScrollList>(kSortRowH, kSortPadX, kSortPadY);
        chev_up_ = &body().add<IconView>(icon_url("chevron-up"));
        chev_up_->set_visible(false);
        chev_down_ = &body().add<IconView>(icon_url("chevron-down"));
        chev_down_->set_visible(false);
    }

    void open(Ui &ui, library::ListSorting current) {
        list_->clear_children();
        const auto &opts = library::local_sortings();
        list_->set_items_count(opts.size());
        View *sel_row = nullptr;
        for (size_t i = 0; i < opts.size(); ++i) {
            const library::ListSorting m = opts[i];
            auto &r = list_->add<OptionRow>(library::sorting_label(m), sorting_icon(m), m == current,
                                            [this, m](Ui &u) {
                                                if (on_select_) on_select_(u, m);
                                                close_morph(u);
                                            });
            r.name = "library.sort." + std::to_string(static_cast<int>(m));
            if (m == current) {
                sel_row = &r;
                list_->request_initial_scroll(i);
            }
        }
        open_morph(ui);
        if (sel_row) ui.focus(sel_row);
    }

    void close(Ui &ui) { close_morph(ui); }

 protected:
    wnk::Rect compute_target_rect() const override {
        const wnk::Rect a = anchor().frame();
        const float x = std::max(theme::kSafeX, a.right() - kSortWindowW);
        const float y = std::min(1080.0f - 40.0f - kSortWindowH, a.bottom() + 10.0f);
        return {x, y, kSortWindowW, kSortWindowH};
    }

    void layout_body(Ui &ui, const wnk::Rect &tgt) override {
        list_->layout(ui, tgt);
        const float csz = 20.0f;
        chev_up_->layout(ui, {tgt.cx() - csz * 0.5f, tgt.y + 4.0f, csz, csz});
        chev_down_->layout(ui, {tgt.cx() - csz * 0.5f, tgt.bottom() - 4.0f - csz, csz, csz});
    }

    void update_body(Ui &, float, float content_a) override {
        chev_up_->set_visible(content_a > 0.05f && list_->can_scroll_up());
        chev_down_->set_visible(content_a > 0.05f && list_->can_scroll_down());
    }

    bool on_wheel(Ui &ui, float notches) override {
        if (!is_open()) return false;
        return list_->handle_wheel(ui, notches);
    }

 private:
    SelectHandler on_select_;
    ScrollList *list_ = nullptr;
    IconView *chev_up_ = nullptr;
    IconView *chev_down_ = nullptr;
};

// ====================================================================================================
// LibraryScreen
// ====================================================================================================
LibraryScreen::LibraryScreen(app::Services &s) : Screen("Library"), s_(s) {
    name = "library";
    auto &col = add<Column>(24);
    col.set_padding({theme::kSafeX, 170, theme::kSafeX, 40});
    col.set_width(Dim::fill()).set_height(Dim::fill());
    auto &head = col.add<wnk::ui::Row>(24);
    head.set_width(Dim::fill());
    head.set_align(Align::Stretch, Align::Center);
    tabs_ = &head.add<LibraryTabs>(tab_titles(s_.library->get()), 0, [this](Ui &, int i) {
        tab_ = i;
        rebuild();
    });
    tabs_->set_width(Dim::fill());
    sort_ = &head.add<SortButton>([this](Ui &ui) { toggle_sorting(ui); });
    sort_->name = "library.sort";
    empty_ = &col.add<ShadowLabel>("");
    grid_ = &col.add<CollectionView>(Axis::Vertical, kColumns, wnk::Size{theme::kPosterW, theme::kPosterH + 56}, 28);
    grid_->set_width(Dim::fill()).set_height(Dim::fill());
    grid_->name = "library.grid";
    grid_->on_activate = [this](Ui &ui, size_t i) {
        if (i >= shown_.size()) return;
        const auto &sh = shown_[i].show;
        runtime::SearchResult item;
        item.name = sh.name;
        item.url = sh.url;
        item.api_name = sh.provider;
        item.type = sh.type;
        item.poster_url = sh.poster_url;
        item.year = sh.year;
        s_.router->open_details(ui, sh.provider, item);
    };
    add<TopBar>(*s_.router, app::Router::Tab::Library);
    sort_dropdown_ = &add<SortDropdown>(*sort_, [this](Ui &, library::ListSorting opt) {
        s_.settings->set(settings::kLibrarySorting, static_cast<int>(opt));
        rebuild();
    });
    sub_ = s_.library->changed.subscribe([this] { rebuild(); });
    rebuild();
}

void LibraryScreen::on_show(Ui &ui) {
    Screen::on_show(ui);
    if (!shown_once_) ui.focus_within(tabs_);
    shown_once_ = true;
}

void LibraryScreen::rebuild() {
    const auto &lib = s_.library->get();
    const auto titles = tab_titles(lib);
    for (size_t i = 0; i < titles.size() && i < tabs_->count(); i++) {
        tabs_->set_tab_text(i, titles[i]);
    }
    const library::WatchType type = library::watch_types()[static_cast<size_t>(tab_)];
    shown_ = lib.bookmarks(type);
    const library::ListSorting cur = sorting();
    library::sort_bookmarks(shown_, cur);
    sort_->set_icon(sorting_icon(cur));
    sort_->set_text(library::sorting_label(cur));
    // Shows whose plugin is not loaded still open: Details reports what the provider answers.
    empty_->set_text(shown_.empty() ? std::string("Nothing in ") + library::watch_type_label(type) +
                                          " yet. Use the bookmark button on a show's page."
                                    : "");
    empty_->set_visible(shown_.empty());
    grid_->set_items(shown_.size(), [this](Ui &, size_t i) {
        const auto &sh = shown_[i].show;
        return std::make_unique<PosterCard>(sh.name, sh.poster_url, sh.provider);
    });
}

library::ListSorting LibraryScreen::sorting() const {
    const long long v = s_.settings->get_int(settings::kLibrarySorting, static_cast<long long>(library::ListSorting::AlphabeticalA));
    for (library::ListSorting m : library::local_sortings()) {
        if (static_cast<long long>(m) == v) return m;
    }
    return library::ListSorting::AlphabeticalA;  // what the local list does with an unsupported one
}

void LibraryScreen::toggle_sorting(Ui &ui) {
    if (sort_dropdown_->is_open()) sort_dropdown_->close(ui);
    else sort_dropdown_->open(ui, sorting());
}

}  // namespace csweb::ui
