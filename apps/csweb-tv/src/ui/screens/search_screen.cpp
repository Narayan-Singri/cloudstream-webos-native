// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/search_screen.hpp"

#include "core/guard.hpp"
#include "settings/preferences.hpp"
#include "ui/theme/search_tokens.hpp"
#include "ui/theme/theme.hpp"
#include "ui/widgets/glass.hpp"
#include "ui/widgets/glass_dialog.hpp"
#include "ui/widgets/glow_controls.hpp"
#include "ui/widgets/hero_backdrop_service.hpp"
#include "ui/widgets/icons.hpp"
#include "ui/widgets/morph_dropdown.hpp"
#include "ui/widgets/pill_button.hpp"
#include "ui/widgets/poster_card.hpp"
#include "ui/widgets/top_bar.hpp"

#include "wnk/log.hpp"
#include "wnk/ui/ui.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace csweb::ui {

using namespace wnk::ui;

namespace {

constexpr const char *kCat = "csweb";
constexpr const char *kHistoryKey = settings::kSearchHistory;
constexpr size_t kHistoryMax = 10;
const wnk::Size kCell{theme::kPosterW, theme::kPosterH + 56};
constexpr float kActionColW = 40.0f;
constexpr float kActionGap = 14.0f;

std::string normalize_query(const std::string &raw) {
    std::string out;
    out.reserve(raw.size());
    bool prev_space = true;
    for (unsigned char c : raw) {
        if (std::isspace(c)) {
            if (!prev_space) {
                out.push_back(' ');
                prev_space = true;
            }
        } else {
            out.push_back(static_cast<char>(c));
            prev_space = false;
        }
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (out.size() > search_tokens::kSearchMaxQueryChars) {
        out.resize(search_tokens::kSearchMaxQueryChars);
        while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) out.pop_back();
        if (!out.empty() && (static_cast<unsigned char>(out.back()) & 0x80)) out.pop_back();
    }
    return out;
}

std::string fold_lower(const std::string &s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        if (c < 0x80) out.push_back(static_cast<char>(std::tolower(c)));
        else out.push_back(static_cast<char>(c));
    }
    return out;
}

bool starts_with_ci(const std::string &haystack, const std::string &prefix) {
    const std::string h = fold_lower(haystack);
    const std::string p = fold_lower(prefix);
    return p.size() <= h.size() && h.compare(0, p.size(), p) == 0;
}

bool equals_ci(const std::string &a, const std::string &b) { return fold_lower(a) == fold_lower(b); }

// Thin horizontal divider under Recent searches / Recommendations headers.
class PanelRule : public View {
 public:
    PanelRule() { set_width(Dim::fill()); }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size available) override { return {available.w, 2.0f}; }
    void draw(Ui &ui) override {
        const wnk::Rect f = frame();
        ui.renderer().fill_rect({f.x, f.y, f.w, 1.5f}, ui.fade(theme::Color::hex(0xFFFFFF48)));
    }
};

// Quiet shimmering placeholder line shown only when suggestions take > 300ms.
class ShimmerLine : public View {
 public:
    explicit ShimmerLine(float width_frac) : width_frac_(width_frac) {}

 protected:
    wnk::Size measure_content(Ui &, wnk::Size available) override { return {available.w, 34.0f}; }
    void draw(Ui &ui) override {
        const wnk::Rect f = frame();
        const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(ui.now_ms() * 0.005));
        const float a = 0.12f + 0.14f * pulse;
        ui.renderer().fill_rect({f.x, f.y + 8.0f, f.w * width_frac_, 18.0f},
                                ui.fade(theme::Color::hex(0xFFFFFFFF).with_alpha(a)), 9.0f);
    }

 private:
    float width_frac_;
};

// Small white icon button with no background (clear "×", row pencil, row "×", header dustbin).
class PlainIconButton : public View {
 public:
    PlainIconButton(std::string icon_name, std::string label, float icon_sz, ClickHandler on_click)
        : icon_sz_(icon_sz), on_click_(std::move(on_click)) {
        set_focusable(true);
        set_focus_ring(false);
        accessible_label = std::move(label);
        icon_ = &add<IconView>(icon_url(icon_name));
    }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size) override { return {kActionColW, 44.0f}; }

    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (e.action != wnk::input::Action::Confirm || !on_click_) return false;
        if (e.phase == wnk::input::Phase::Press) on_click_(ui);
        return true;
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        const float target = ui.is_focused(this) ? 1.0f : 0.0f;
        hover_t_ += (target - hover_t_) * std::min(1.0f, dt / 0.15f);
    }

    void layout_content(Ui &ui, const wnk::Rect &c) override {
        const float sz = icon_sz_ * (1.0f + 0.15f * hover_t_);
        icon_->layout(ui, {c.x + (c.w - sz) * 0.5f, c.y + (c.h - sz) * 0.5f, sz, sz});
    }

    void draw(Ui &ui) override {
        if (hover_t_ > 0.01f) {
            const wnk::Rect f = frame();
            const float r = 18.0f;
            ui.renderer().fill_rect({f.x + f.w * 0.5f - r, f.y + f.h * 0.5f - r + 2.0f, r * 2.0f, r * 2.0f},
                                    ui.fade(theme::Color::hex(0x000000FF).with_alpha(0.32f * hover_t_)), r);
        }
    }

 private:
    float icon_sz_;
    ClickHandler on_click_;
    IconView *icon_ = nullptr;
    float hover_t_ = 0.0f;
};

// Plain white single-line ellipsised row title (1.03x left-origin scale + drop shadow + ">" chevron on focus).
class PanelRowTitleButton : public View {
 public:
    PanelRowTitleButton(std::string text, ClickHandler on_click)
        : text_(std::move(text)), on_click_(std::move(on_click)) {
        set_focusable(true);
        set_focus_ring(false);
        set_width(Dim::fill());
        accessible_label = text_;
        chev_shadow_ = &add<IconView>(icon_url("chevron-right", true));
        chev_shadow_->set_opacity(0.0f);
        chev_shadow_->set_visible(false);
        chev_ = &add<IconView>(icon_url("chevron-right"));
        chev_->set_opacity(0.0f);
        chev_->set_visible(false);
    }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size available) override { return {available.w, 44.0f}; }

    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (e.action != wnk::input::Action::Confirm || !on_click_) return false;
        if (e.phase == wnk::input::Phase::Press) on_click_(ui);
        return true;
    }

    void layout_content(Ui &ui, const wnk::Rect &c) override {
        const float csz = 16.0f;
        const float cx = c.x + 2.0f + 4.0f * hover_t_;
        const float cy = c.y + (c.h - csz) * 0.5f;
        chev_shadow_->layout(ui, {cx, cy + 1.5f, csz, csz});
        chev_->layout(ui, {cx, cy, csz, csz});
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        const float target = ui.is_focused(this) ? 1.0f : 0.0f;
        const float prev = hover_t_;
        hover_t_ += (target - hover_t_) * std::min(1.0f, dt / 0.15f);
        const bool show_chev = hover_t_ > 0.01f;
        chev_->set_visible(show_chev);
        chev_shadow_->set_visible(show_chev);
        chev_->set_opacity(hover_t_);
        chev_shadow_->set_opacity(0.45f * hover_t_);
        if (std::fabs(hover_t_ - prev) > 0.001f) layout_content(ui, frame());
    }

    void draw(Ui &ui) override {
        auto &r = ui.renderer();
        const wnk::Rect f = frame();
        const float sz = 27.0f * (1.0f + 0.03f * hover_t_);
        const float alpha = 0.88f + 0.12f * hover_t_;
        const wnk::render::TextStyle fg{ui.theme().regular, sz,
                                        ui.fade(theme::Color::hex(0xFFFFFFFF).with_alpha(alpha))};
        const float tx = f.x + 22.0f * hover_t_;
        const float room = std::max(0.0f, f.right() - 8.0f - tx);
        std::string shown = text_;
        if (r.measure_text(fg, shown) > room) {
            const auto lines = Label::wrap(r, fg, shown, room, 1);
            shown = lines.empty() ? std::string() : lines.front();
        }
        const float y = f.y + (f.h - r.line_height(fg)) * 0.5f + r.ascent(fg);
        if (hover_t_ > 0.01f) {
            const wnk::render::TextStyle sh{ui.theme().regular, sz,
                                            ui.fade(theme::Color::hex(0x000000FF).with_alpha(0.45f * hover_t_))};
            r.draw_text(sh, {tx, y + 2.0f}, shown);
        }
        r.draw_text(fg, {tx, y}, shown);
    }

 private:
    std::string text_;
    ClickHandler on_click_;
    IconView *chev_shadow_ = nullptr;
    IconView *chev_ = nullptr;
    float hover_t_ = 0.0f;
};

// Inner "Search" oval pill inside the SearchBar:
//   Default (idle/unfocused, empty OR typed): exact NavBar active-tab look (theme::kSurfaceRaised + white fg).
//   Hover/Focus: solid white (theme::kFocusFill) + black fg (theme::kOnFocus), 200ms transition.
class SearchInnerPill : public View {
 public:
    explicit SearchInnerPill(ClickHandler on_click) : on_click_(std::move(on_click)) {
        set_focusable(true);
        set_focus_ring(false);
        accessible_label = "Search";
        icon_light_ = &add<IconView>(icon_url("search"));
        icon_dark_ = &add<IconView>(icon_url("search", true));
        icon_dark_->set_visible(false);
    }

    void set_bar_state(bool on, float bar_hover_t, const wnk::Rect &bar_rect) {
        bar_hovered_ = on;
        bar_hover_t_ = bar_hover_t;
        bar_rect_ = bar_rect;
        has_bar_rect_ = true;
    }

 protected:
    wnk::Size measure_content(Ui &ui, wnk::Size) override {
        const auto m = PillButton::nav_metrics();
        const wnk::render::TextStyle ts{ui.theme().bold, m.text_size, theme::kText};
        const float tw = ui.renderer().measure_text(ts, "Search");
        return {m.h_pad * 2.0f + m.icon_size + m.icon_gap + tw, m.height};
    }

    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (e.action != wnk::input::Action::Confirm || !on_click_) return false;
        if (e.phase == wnk::input::Phase::Press) on_click_(ui);
        return true;
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        const bool focused = ui.is_focused(this);
        focus_t_ += ((focused ? 1.0f : 0.0f) - focus_t_) * std::min(1.0f, dt / 0.20f);
        grow_t_ += (((focused || bar_hovered_) ? 1.0f : 0.0f) - grow_t_) * std::min(1.0f, dt / 0.22f);
        const bool dark_fg = focus_t_ >= 0.45f;
        if (dark_fg != shown_dark_) {
            shown_dark_ = dark_fg;
            icon_light_->set_visible(!dark_fg);
            icon_dark_->set_visible(dark_fg);
        }
        if (std::fabs(grow_t_ - last_layout_grow_t_) > 0.001f ||
            std::fabs(bar_hover_t_ - last_layout_bar_t_) > 0.001f) {
            last_layout_grow_t_ = grow_t_;
            last_layout_bar_t_ = bar_hover_t_;
            layout_content(ui, frame());
        }
    }

    void layout_content(Ui &ui, const wnk::Rect &c) override {
        const auto m = PillButton::nav_metrics();
        const wnk::Rect f = pill_rect(c);
        const float isz = m.icon_size * (1.0f + 0.05f * grow_t_);
        const float ts_sz = m.text_size * (1.0f + 0.05f * grow_t_);
        const float gap = m.icon_gap * (1.0f + 0.05f * grow_t_);
        const wnk::render::TextStyle ts{ui.theme().bold, ts_sz, theme::kText};
        const float tw = ui.renderer().measure_text(ts, "Search");
        const float group_w = isz + gap + tw;
        const float group_x = f.x + (f.w - group_w) * 0.5f;
        const wnk::Rect ir{group_x, f.y + (f.h - isz) * 0.5f, isz, isz};
        icon_light_->layout(ui, ir);
        icon_dark_->layout(ui, ir);
    }

    void draw(Ui &ui) override {
        const auto m = PillButton::nav_metrics();
        const wnk::Rect f = pill_rect(frame());
        const float rad = f.h * 0.5f;
        auto &r = ui.renderer();

        // Default = theme::kSurfaceRaised (NavBar selected tab); Focused = theme::kFocusFill (white).
        const theme::Color idle_c = theme::kSurfaceRaised;
        const theme::Color foc_c = theme::kFocusFill;
        const float cr = idle_c.r + (foc_c.r - idle_c.r) * focus_t_;
        const float cg = idle_c.g + (foc_c.g - idle_c.g) * focus_t_;
        const float cb = idle_c.b + (foc_c.b - idle_c.b) * focus_t_;
        const float ca = idle_c.a + (foc_c.a - idle_c.a) * focus_t_;
        r.fill_rect(f, ui.fade(theme::Color{cr, cg, cb, ca}), rad);

        const theme::Color fg = shown_dark_ ? theme::kOnFocus : theme::kText;
        const float ts_sz = m.text_size * (1.0f + 0.05f * grow_t_);
        const wnk::render::TextStyle ts{ui.theme().bold, ts_sz, ui.fade(fg)};
        const float tw = r.measure_text(ts, "Search");
        const float isz = m.icon_size * (1.0f + 0.05f * grow_t_);
        const float gap = m.icon_gap * (1.0f + 0.05f * grow_t_);
        const float group_w = isz + gap + tw;
        const float text_x = f.x + (f.w - group_w) * 0.5f + isz + gap;
        const float baseline = f.y + (f.h - r.line_height(ts)) * 0.5f + r.ascent(ts);
        r.draw_text(ts, {text_x, baseline}, "Search");
    }

 private:
    wnk::Rect pill_rect(const wnk::Rect &base) const {
        const float inset = search_tokens::kSearchPillInset;
        const float nw = base.w * (1.0f + 0.08f * grow_t_);
        const float nh = base.h * (1.0f + 0.14f * grow_t_);
        if (!has_bar_rect_ || bar_rect_.w <= 0.0f) {
            return {base.right() - nw, base.y + (base.h - nh) * 0.5f, nw, nh};
        }
        const float right = bar_rect_.right() - inset;
        return {right - nw, bar_rect_.y + (bar_rect_.h - nh) * 0.5f, nw, nh};
    }

    ClickHandler on_click_;
    IconView *icon_light_ = nullptr;
    IconView *icon_dark_ = nullptr;
    bool shown_dark_ = false;
    bool bar_hovered_ = false;
    bool has_bar_rect_ = false;
    wnk::Rect bar_rect_{};
    float focus_t_ = 0.0f;
    float grow_t_ = 0.0f;
    float bar_hover_t_ = 0.0f;
    float last_layout_grow_t_ = -1.0f;
    float last_layout_bar_t_ = -1.0f;
};

// Long SearchBar pill using NavBar's glass::panel_style():
//   - Grows vertically (~14%) and slightly horizontally (~1.5%) + 2px lift on focus/hover, NO extra shadow, NO tint change.
//   - Uses lightweight flat fill during tab slide, then fades in glass::Surface over 200ms.
class SearchBarContainer : public wnk::ui::Row {
 public:
    SearchBarContainer() : Row(18.0f) {
        set_width(Dim::fill());
        set_height(Dim::fixed(search_tokens::kSearchBarHeight));
        const float inset = search_tokens::kSearchPillInset;
        set_padding({28.0f, inset, inset, inset});
        set_align(Align::Stretch, Align::Center);
    }

    void trigger_shake(double now_ms) { shake_until_ms_ = now_ms + 320.0; }
    void set_lightweight(bool on) {
        lightweight_ = on;
        if (on) glass_fade_t_ = 0.0f;
    }
    float hover_t() const { return hover_t_; }
    wnk::Rect expanded_rect() const {
        const wnk::Rect base = frame();
        const float sx = 1.0f + 0.015f * hover_t_;
        const float sy = 1.0f + 0.14f * hover_t_;
        const float nw = base.w * sx, nh = base.h * sy;
        return {base.x + (base.w - nw) * 0.5f + last_dx_,
                base.y + (base.h - nh) * 0.5f - 2.0f * hover_t_, nw, nh};
    }

 protected:
    void update(Ui &ui, float dt) override {
        Row::update(ui, dt);
        const bool active = ui.has_focus_within(this);
        hover_t_ += ((active ? 1.0f : 0.0f) - hover_t_) * std::min(1.0f, dt / 0.22f);
        if (!lightweight_ && glass_fade_t_ < 1.0f) {
            glass_fade_t_ = std::min(1.0f, glass_fade_t_ + dt / 0.20f);
        }
        const double rem = shake_until_ms_ - ui.now_ms();
        last_dx_ = (rem > 0.0) ? std::sin(static_cast<float>(rem / 320.0) * 26.0f) * 10.0f *
                                     static_cast<float>(rem / 320.0)
                               : 0.0f;
    }

    void draw(Ui &ui) override {
        const wnk::Rect f = expanded_rect();
        const float rad = f.h * 0.5f;
        auto &r = ui.renderer();
        if (lightweight_ || glass_fade_t_ < 0.99f) {
            r.fill_rect(f, ui.fade(theme::kGlass), rad);
            r.stroke_rect(f, ui.fade(theme::kGlassBorder), 1.0f, rad);
        }
        if (!lightweight_ && glass_fade_t_ > 0.01f) {
            surface_.draw(ui, f, rad, glass::panel_style(), ui.alpha() * glass_fade_t_, {}, glass::scroll_shift(*this));
        }
    }

 private:
    float hover_t_ = 0.0f;
    float glass_fade_t_ = 1.0f;
    float last_dx_ = 0.0f;
    bool lightweight_ = false;
    double shake_until_ms_ = 0.0;
    glass::Surface surface_;
};

// Circular Filter button using NavBar's glass::panel_style(), tile-like grow on hover/focus, NO extra shadow/tint.
class FilterCircleButton : public View {
 public:
    explicit FilterCircleButton(ClickHandler on_click) : on_click_(std::move(on_click)) {
        set_focusable(true);
        set_focus_ring(false);
        accessible_label = "Filters";
        icon_ = &add<IconView>(icon_url("filter"));
    }

    void set_active_badge(bool on) { badge_ = on; }
    void set_lightweight(bool on) {
        lightweight_ = on;
        if (on) glass_fade_t_ = 0.0f;
    }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size) override {
        return {search_tokens::kSearchBarHeight, search_tokens::kSearchBarHeight};
    }

    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (e.action != wnk::input::Action::Confirm || !on_click_) return false;
        if (e.phase == wnk::input::Phase::Press) on_click_(ui);
        return true;
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        hover_t_ += ((ui.is_focused(this) ? 1.0f : 0.0f) - hover_t_) * std::min(1.0f, dt / 0.22f);
        if (!lightweight_ && glass_fade_t_ < 1.0f) {
            glass_fade_t_ = std::min(1.0f, glass_fade_t_ + dt / 0.20f);
        }
    }

    void layout_content(Ui &ui, const wnk::Rect &c) override {
        const float sz = 30.0f * (1.0f + 0.08f * hover_t_);
        icon_->layout(ui, {c.x + (c.w - sz) * 0.5f, c.y + (c.h - sz) * 0.5f - 2.0f * hover_t_, sz, sz});
    }

    void draw(Ui &ui) override {
        const wnk::Rect base = frame();
        const float s = 1.0f + 0.08f * hover_t_;
        const float nw = base.w * s, nh = base.h * s;
        const wnk::Rect f{base.x + (base.w - nw) * 0.5f, base.y + (base.h - nh) * 0.5f - 2.0f * hover_t_, nw, nh};
        const float rad = f.h * 0.5f;
        auto &r = ui.renderer();
        if (lightweight_ || glass_fade_t_ < 0.99f) {
            r.fill_rect(f, ui.fade(theme::kGlass), rad);
            r.stroke_rect(f, ui.fade(theme::kGlassBorder), 1.0f, rad);
        }
        if (!lightweight_ && glass_fade_t_ > 0.01f) {
            surface_.draw(ui, f, rad, glass::panel_style(), ui.alpha() * glass_fade_t_, {}, glass::scroll_shift(*this));
        }
        if (badge_) {
            r.fill_rect({f.right() - 16.0f, f.y + 6.0f, 11.0f, 11.0f}, ui.fade(theme::Color::hex(0xFFFFFFFF)), 5.5f);
        }
    }

 private:
    ClickHandler on_click_;
    IconView *icon_ = nullptr;
    bool badge_ = false;
    bool lightweight_ = false;
    float hover_t_ = 0.0f;
    float glass_fade_t_ = 1.0f;
    glass::Surface surface_;
};

// 40px squircle panel using NavBar's glass::panel_style(), content-sized height (no hover tint/growth).
class SearchSquirclePanel : public wnk::ui::Column {
 public:
    SearchSquirclePanel() : Column(0.0f) {
        set_width(Dim::fill());
        set_height(Dim::fixed(100.0f));
        set_padding({34.0f, 24.0f, 34.0f, 22.0f});
    }

    void set_target_height(float h, bool snap) {
        target_h_ = std::clamp(h, 80.0f, search_tokens::kSearchPanelMaxHeight);
        if (snap || lightweight_) {
            cur_h_ = target_h_;
            set_height(Dim::fixed(cur_h_));
        }
    }

    void set_lightweight(bool on) {
        lightweight_ = on;
        if (on) glass_fade_t_ = 0.0f;
    }

 protected:
    void update(Ui &ui, float dt) override {
        Column::update(ui, dt);
        if (!lightweight_ && glass_fade_t_ < 1.0f) {
            glass_fade_t_ = std::min(1.0f, glass_fade_t_ + dt / 0.20f);
        }
        if (!lightweight_ && std::fabs(cur_h_ - target_h_) > 0.5f) {
            cur_h_ += (target_h_ - cur_h_) * std::min(1.0f, dt / 0.18f);
            set_height(Dim::fixed(cur_h_));
        }
    }

    void draw(Ui &ui) override {
        const wnk::Rect f = frame();
        const float rad = search_tokens::kSearchPanelRadius;
        auto &r = ui.renderer();
        if (lightweight_ || glass_fade_t_ < 0.99f) {
            r.fill_rect(f, ui.fade(theme::kGlass), rad);
            r.stroke_rect(f, ui.fade(theme::kGlassBorder), 1.0f, rad);
        }
        if (!lightweight_ && glass_fade_t_ > 0.01f) {
            surface_.draw(ui, f, rad, glass::panel_style(), ui.alpha() * glass_fade_t_, {}, glass::scroll_shift(*this));
        }
    }

 private:
    float cur_h_ = 100.0f;
    float target_h_ = 100.0f;
    float glass_fade_t_ = 1.0f;
    bool lightweight_ = false;
    glass::Surface surface_;
};

}  // namespace

// ====================================================================================================
// FilterDropdown: MorphDropdown specialization for Search Filters (replaces GlassDialog)
// ====================================================================================================
class FilterDropdown : public MorphDropdown {
 public:
    using ChangeFn = std::function<void(Ui &, const std::set<std::string> &)>;
    using CloseFn = std::function<void(Ui &)>;

    FilterDropdown(View &anchor, ChangeFn on_change, CloseFn on_close)
        : MorphDropdown(anchor, 28.0f), on_change_(std::move(on_change)), on_close_(std::move(on_close)) {
        reset_btn_ = &body().add<ResetIconButton>([this](Ui &u) {
            selected_ = settings::default_chip_types();
            sync_rows();
            if (on_change_) on_change_(u, selected_);
        });
        reset_btn_->name = "search.filter.reset";
        header_ = &body().add<FilterHeaderView>(*reset_btn_);
        list_ = &body().add<ScrollList>(56.0f, 8.0f, 6.0f);
        chev_up_ = &body().add<IconView>(icon_url("chevron-up"));
        chev_up_->set_visible(false);
        chev_down_ = &body().add<IconView>(icon_url("chevron-down"));
        chev_down_->set_visible(false);
        set_on_open_changed([this](bool open) {
            if (!open && on_close_) {
                if (Ui *u = ui()) on_close_(*u);
            }
        });
    }

    void open(Ui &ui, const std::vector<runtime::Provider> &providers, std::set<std::string> selected) {
        selected_ = std::move(selected);
        chips_.clear();
        rows_.clear();
        list_->clear_children();
        View *first_sel = nullptr, *first_row = nullptr;
        size_t first_sel_idx = 0;
        for (const auto &chip : settings::type_chips()) {
            if (!settings::chip_visible(chip, providers)) continue;
            const size_t idx = chips_.size();
            const bool on = settings::chip_selected(chip, selected_);
            auto &r = list_->add<OptionRow>(chip.label, "", on, [this, chip, idx](Ui &u) {
                selected_ = settings::toggle_chip(chip, selected_);
                if (idx < rows_.size()) rows_[idx]->set_selected(settings::chip_selected(chip, selected_));
                if (on_change_) on_change_(u, selected_);
            });
            r.set_pill_selected_style(true);
            r.name = "chip." + chip.label;
            chips_.push_back(chip);
            rows_.push_back(&r);
            if (!first_row) first_row = &r;
            if (on && !first_sel) {
                first_sel = &r;
                first_sel_idx = idx;
            }
        }
        list_->set_items_count(rows_.size());
        if (first_sel) list_->request_initial_scroll(first_sel_idx);
        open_morph(ui);
        if (first_sel) ui.focus(first_sel);
        else if (first_row) ui.focus(first_row);
    }

 protected:
    wnk::Rect compute_target_rect() const override {
        const wnk::Rect a = anchor().frame();
        const float w = 400.0f;
        const float rows_h = static_cast<float>(std::max<size_t>(1, rows_.size())) * 56.0f + 12.0f;
        const float h = std::min(460.0f, 118.0f + rows_h);
        const float x = std::max(theme::kSafeX, a.right() - w);
        const float y = std::min(1080.0f - 40.0f - h, a.bottom() + 10.0f);
        return {x, y, w, h};
    }

    void layout_body(Ui &ui, const wnk::Rect &tgt) override {
        const float px = 24.0f, py = 20.0f;
        const float x = tgt.x + px;
        const float w = std::max(0.0f, tgt.w - px * 2.0f);
        header_->layout(ui, {x, tgt.y + py, w, 70.0f});
        const float ly = tgt.y + py + 78.0f;
        const float lh = std::max(56.0f, tgt.bottom() - py - ly);
        const wnk::Rect lr{x, ly, w, lh};
        list_->layout(ui, lr);
        const float csz = 20.0f;
        chev_up_->layout(ui, {lr.cx() - csz * 0.5f, lr.y + 2.0f, csz, csz});
        chev_down_->layout(ui, {lr.cx() - csz * 0.5f, lr.bottom() - 2.0f - csz, csz, csz});
    }

    void update_body(Ui &, float, float content_a) override {
        const bool show = content_a > 0.05f;
        chev_up_->set_visible(show && list_->can_scroll_up());
        chev_down_->set_visible(show && list_->can_scroll_down());
    }

    bool on_wheel(Ui &ui, float notches) override {
        if (!is_open()) return false;
        return list_->handle_wheel(ui, notches);
    }

 private:
    class ResetIconButton : public View {
     public:
        explicit ResetIconButton(ClickHandler on_click) : on_click_(std::move(on_click)) {
            set_focusable(true);
            set_focus_ring(false);
            accessible_label = "Reset";
            icon_ = &add<IconView>(icon_url("refresh"));
        }

     protected:
        wnk::Size measure_content(Ui &, wnk::Size) override { return {44.0f, 44.0f}; }

        bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
            if (e.action == wnk::input::Action::Confirm && e.phase == wnk::input::Phase::Press && on_click_) {
                on_click_(ui);
                return true;
            }
            return false;
        }

        void layout_content(Ui &ui, const wnk::Rect &c) override {
            const float sz = 22.0f * (1.0f + 0.06f * hover_t_);
            icon_->layout(ui, {c.cx() - sz * 0.5f, c.cy() - sz * 0.5f, sz, sz});
        }

        void update(Ui &ui, float dt) override {
            View::update(ui, dt);
            const float prev = hover_t_;
            hover_t_ += ((ui.is_focused(this) ? 1.0f : 0.0f) - hover_t_) * std::min(1.0f, dt / 0.15f);
            if (std::fabs(hover_t_ - prev) > 0.001f) layout_content(ui, frame());
        }

        void draw(Ui &ui) override {
            auto &r = ui.renderer();
            const wnk::Rect f = frame();
            if (hover_t_ > 0.02f) {
                r.fill_rect(f, ui.fade(theme::kSurfaceRaised.with_alpha(theme::kSurfaceRaised.a * hover_t_)),
                            f.h * 0.5f);
                const wnk::render::TextStyle sh{ui.theme().regular, 16.0f,
                                                ui.fade(theme::Color::hex(0x00000080).with_alpha(0.55f * hover_t_))};
                const wnk::render::TextStyle fg{ui.theme().regular, 16.0f, ui.fade(theme::kText.with_alpha(hover_t_))};
                const float tw = r.measure_text(fg, "Reset");
                const float tx = f.cx() - tw * 0.5f;
                const float ty = f.bottom() + 2.0f + r.ascent(fg);
                r.draw_text(sh, {tx, ty + 1.5f}, "Reset");
                r.draw_text(fg, {tx, ty}, "Reset");
            }
        }

     private:
        ClickHandler on_click_;
        IconView *icon_ = nullptr;
        float hover_t_ = 0.0f;
    };

    class FilterHeaderView : public View {
     public:
        explicit FilterHeaderView(ResetIconButton &reset_btn) : reset_btn_(reset_btn) {}

     protected:
        void layout_content(Ui &ui, const wnk::Rect &c) override {
            reset_btn_.layout(ui, {c.right() - 44.0f, c.y, 44.0f, 44.0f});
        }

        void draw(Ui &ui) override {
            auto &r = ui.renderer();
            const wnk::Rect f = frame();
            const wnk::render::TextStyle tfg{ui.theme().bold, theme::kHeadline, ui.fade(theme::kText)};
            const float ty = f.y + r.ascent(tfg);
            r.draw_text(tfg, {f.x, ty}, "Filters");
            const wnk::render::TextStyle sfg{ui.theme().regular, theme::kMicro,
                                             ui.fade(theme::kText.with_alpha(0.80f))};
            r.draw_text(sfg, {f.x, f.y + r.line_height(tfg) + 4.0f + r.ascent(sfg)},
                        "Choose which media types are searched.");
            r.fill_rect({f.x, f.bottom() - 1.0f, f.w, 1.0f}, ui.fade(theme::kText.with_alpha(0.45f)), 0.0f);
        }

     private:
        ResetIconButton &reset_btn_;
    };

    void sync_rows() {
        for (size_t i = 0; i < chips_.size() && i < rows_.size(); ++i) {
            rows_[i]->set_selected(settings::chip_selected(chips_[i], selected_));
        }
    }

    ChangeFn on_change_;
    CloseFn on_close_;
    ResetIconButton *reset_btn_ = nullptr;
    FilterHeaderView *header_ = nullptr;
    ScrollList *list_ = nullptr;
    IconView *chev_up_ = nullptr;
    IconView *chev_down_ = nullptr;
    std::vector<settings::TypeChip> chips_;
    std::vector<OptionRow *> rows_;
    std::set<std::string> selected_;
};

SearchScreen::SearchScreen(app::Services &s, bool standalone) : Screen("Search"), s_(s), standalone_(standalone) {
    name = "search";

    if (standalone_) add<SharedBlurredBackdropView>();

    content_layer_ = &add<Column>(28.0f);
    content_layer_->set_width(Dim::fill()).set_height(Dim::fill());
    static_cast<Column *>(content_layer_)->set_padding({theme::kSafeX, 146.0f, theme::kSafeX, 44.0f});

    // Top row: long frosted SearchBar + circular FilterButton
    auto &bar_row = content_layer_->add<wnk::ui::Row>(18.0f);
    bar_row.set_width(Dim::fill());
    bar_row.set_align(Align::Stretch, Align::Center);

    auto &bar = bar_row.add<SearchBarContainer>();
    search_bar_ = &bar;

    auto &tf = bar.add<GlowTextField>("Search movies and shows");
    tf.set_chromeless(true);
    tf.set_width(Dim::fill());
    tf.set_max_length(search_tokens::kSearchMaxQueryChars);
    tf.name = "search.field";
    tf.set_on_change([this](Ui &ui, const std::string &text) { text_changed(ui, text); });
    tf.set_on_submit([this](Ui &ui, const std::string &q) { search(ui, q); });
    field_ = &tf;

    auto &clr = bar.add<PlainIconButton>("close", "Clear search", 22.0f, [this](Ui &ui) {
        field_->set_text("");
        clear_suggestions();
        query_.clear();
        show_results_mode(false);
        rebuild_panel();
        ui.focus(field_);
    });
    clr.set_visible(false);
    clr.name = "search.clear";
    clear_text_btn_ = &clr;

    auto &pill = bar.add<SearchInnerPill>([this](Ui &ui) { search(ui, field_->text()); });
    pill.name = "search.go";
    search_pill_ = &pill;

    auto &flt = bar_row.add<FilterCircleButton>([this](Ui &ui) { open_filter_popup(ui); });
    flt.name = "search.filter";
    filter_btn_ = &flt;
    refresh_filter_badge();

    // Recent / Recommendations squircle panel
    auto &panel = content_layer_->add<SearchSquirclePanel>();
    panel_box_ = &panel;
    auto &ps = panel.add<ScrollView>();
    ps.set_width(Dim::fill()).set_height(Dim::fill());
    ps.margin = 40.0f;
    panel_scroll_ = &ps;
    panel_content_ = &ps.add<Column>(10.0f);
    panel_content_->set_width(Dim::fill());

    // Results area (replaces panel when query is active)
    results_scroll_ = &content_layer_->add<ScrollView>();
    results_scroll_->set_width(Dim::fill()).set_height(Dim::fill());
    results_scroll_->set_visible(false);
    auto &res_col = results_scroll_->add<Column>(18.0f);
    res_col.set_width(Dim::fill());
    status_ = &res_col.add<Label>("");
    status_->set_color(theme::kTextSecondary).set_max_lines(2).set_font_size(theme::kLabel);
    status_->set_visible(false);
    results_ = &res_col.add<Column>(20.0f);
    results_->set_width(Dim::fill());

    top_bar_ = &add<TopBar>(*s_.router, app::Router::Tab::Search);
    top_bar_->follow(results_scroll_);

    filter_dropdown_ = &add<FilterDropdown>(
        *filter_btn_,
        [this](Ui &, const std::set<std::string> &types) {
            settings::put_set(*s_.settings, settings::kSearchTypes, types);
            refresh_filter_badge();
        },
        [this](Ui &u) {
            refresh_filter_badge();
            if (!query_.empty()) search(u, query_);
        });

    plugins_sub_ = s_.plugins_changed.subscribe([this] { refresh_filter_badge(); });
    profile_sub_ = s_.profile_changed.subscribe([this] {
        if (field_) field_->set_text("");
        query_.clear();
        clear_suggestions();
        show_results_mode(false);
        rebuild_panel();
        refresh_filter_badge();
    });

    rebuild_panel();
}

SearchScreen::~SearchScreen() {
    cancel();
    suggest_cancel_.cancel();
}

void SearchScreen::focus_primary(Ui &ui) {
    if (lightweight_slide_) {
        defer_focus_field_ = true;
        if (search_pill_) ui.focus(search_pill_);  // focus without opening webOS OSK mid-slide
        return;
    }
    if (field_) ui.focus(field_);
}

void SearchScreen::set_lightweight_slide(bool on) {
    lightweight_slide_ = on;
    if (auto *sb = dynamic_cast<SearchBarContainer *>(search_bar_)) sb->set_lightweight(on);
    if (auto *fb = dynamic_cast<FilterCircleButton *>(filter_btn_)) fb->set_lightweight(on);
    if (auto *sp = dynamic_cast<SearchSquirclePanel *>(panel_box_)) sp->set_lightweight(on);
    for (auto &g : groups_) {
        if (g && g->rail) g->rail->set_edge_scroll_enabled(!on);
    }
}

void SearchScreen::on_slide_settled(Ui &ui) {
    set_lightweight_slide(false);
    if (panel_dirty_ && query_.empty()) {
        panel_dirty_ = false;
        rebuild_panel();
    }
    if (defer_focus_field_) {
        defer_focus_field_ = false;
        if (field_) ui.focus(field_);
    }
}

void SearchScreen::on_show(Ui &ui) {
    Screen::on_show(ui);
    refresh_filter_badge();
    if (query_.empty()) {
        if (lightweight_slide_) panel_dirty_ = true;
        else rebuild_panel();
    }
    if (!shown_) {
        focus_primary(ui);
        shown_ = true;
    }
}

void SearchScreen::on_hide(Ui &ui) {
    if (field_) ui.end_text_input(field_);
    Screen::on_hide(ui);
}

bool SearchScreen::on_back(Ui &ui) {
    if (!query_.empty()) {
        query_.clear();
        cancel();
        show_results_mode(false);
        rebuild_panel();
        ui.focus(field_);
        return true;
    }
    if (panel_box_ && ui.has_focus_within(panel_box_)) {
        ui.focus(field_);
        return true;
    }
    return Screen::on_back(ui);
}

bool SearchScreen::on_action(Ui &ui, const wnk::input::ActionEvent &e) {
    if (e.phase == wnk::input::Phase::Press && e.action == wnk::input::Action::Down) {
        if (search_bar_ && (ui.has_focus_within(search_bar_) || ui.focused() == filter_btn_)) {
            if (panel_box_ && panel_box_->visible() && first_panel_focus_) {
                ui.focus(first_panel_focus_);
                return true;
            }
        }
    }
    return Screen::on_action(ui, e);
}

void SearchScreen::start_query(Ui &ui, const std::string &query) {
    field_->set_text(query);
    search(ui, query);
}

void SearchScreen::cancel() {
    for (auto &kv : running_) s_.runtime->cancel(kv.first);
    running_.clear();
}

void SearchScreen::show_results_mode(bool on) {
    if (panel_box_) panel_box_->set_visible(!on);
    if (results_scroll_) results_scroll_->set_visible(on);
}

std::vector<std::string> SearchScreen::load_history() const {
    std::vector<std::string> out;
    const auto raw = s_.settings->get_string(kHistoryKey);
    const auto arr = nlohmann::json::parse(raw.empty() ? "[]" : raw, nullptr, false);
    if (!arr.is_array()) return out;
    for (const auto &e : arr) {
        if (!e.is_string()) continue;
        const std::string t = normalize_query(e.get<std::string>());
        if (t.empty()) continue;
        const bool dup = std::any_of(out.begin(), out.end(), [&](const std::string &x) { return equals_ci(x, t); });
        if (!dup && out.size() < kHistoryMax) out.push_back(t);
    }
    return out;
}

void SearchScreen::save_history_query(const std::string &q) {
    auto cur = load_history();
    cur.erase(std::remove_if(cur.begin(), cur.end(), [&](const std::string &x) { return equals_ci(x, q); }), cur.end());
    cur.insert(cur.begin(), q);
    if (cur.size() > kHistoryMax) cur.resize(kHistoryMax);
    nlohmann::json arr = nlohmann::json::array();
    for (const auto &s : cur) arr.push_back(s);
    s_.settings->set(kHistoryKey, arr.dump());
}

void SearchScreen::clear_history(Ui &ui) {
    s_.settings->set(kHistoryKey, "[]");
    rebuild_panel();
    ui.focus(first_panel_focus_ ? first_panel_focus_ : static_cast<View *>(field_));
}

void SearchScreen::delete_history_item(Ui &ui, const std::string &item, size_t row_index) {
    auto cur = load_history();
    cur.erase(std::remove_if(cur.begin(), cur.end(), [&](const std::string &x) { return equals_ci(x, item); }),
              cur.end());
    nlohmann::json arr = nlohmann::json::array();
    for (const auto &s : cur) arr.push_back(s);
    s_.settings->set(kHistoryKey, arr.dump());
    rebuild_panel();

    const std::string target_prefix = "search.recent.del.";
    View *focus_next = nullptr;
    if (!cur.empty()) {
        const size_t want = std::min(row_index, cur.size() - 1);
        for (const auto &ch : panel_content_->children()) {
            for (const auto &sub : ch->children()) {
                if (sub->name == target_prefix + std::to_string(want)) focus_next = sub.get();
            }
        }
    }
    ui.focus(focus_next ? focus_next : (first_panel_focus_ ? first_panel_focus_ : static_cast<View *>(field_)));
}

void SearchScreen::refresh_filter_badge() {
    const auto chosen = settings::get_set(*s_.settings, settings::kSearchTypes, settings::default_chip_types());
    const auto defaults = settings::default_chip_types();
    if (auto *fb = dynamic_cast<FilterCircleButton *>(filter_btn_)) {
        fb->set_active_badge(chosen != defaults);
    }
}

void SearchScreen::open_filter_popup(Ui &ui) {
    if (!filter_dropdown_) return;
    if (filter_dropdown_->is_open()) {
        filter_dropdown_->close_morph(ui);
        return;
    }
    const auto valid = settings::preferred_providers(s_.plugins->providers(), settings::read_filters(*s_.settings), false);
    filter_dropdown_->open(ui, valid,
                           settings::get_set(*s_.settings, settings::kSearchTypes, settings::default_chip_types()));
}

void SearchScreen::text_changed(Ui &ui, const std::string &text) {
    const std::string q = normalize_query(text);
    if (clear_text_btn_) clear_text_btn_->set_visible(!text.empty());
    if (!query_.empty()) {
        query_.clear();
        cancel();
        show_results_mode(false);
    }
    if (q.empty()) {
        clear_suggestions();
        rebuild_panel();
        return;
    }
    rebuild_panel();
    if (!s_.settings->get_bool(settings::kSearchSuggestions, true)) return;
    suggest_text_ = q;
    suggest_due_ms_ = ui.now_ms() + search::kSuggestDebounceMs;
}

void SearchScreen::update(Ui &ui, float dt) {
    Screen::update(ui, dt);
    if (auto *sp = dynamic_cast<SearchInnerPill *>(search_pill_)) {
        auto *sb = dynamic_cast<SearchBarContainer *>(search_bar_);
        const bool hovered = sb && ui.has_focus_within(sb);
        if (sb) sp->set_bar_state(hovered, sb->hover_t(), sb->expanded_rect());
    }
    if (suggest_due_ms_ > 0.0 && ui.now_ms() >= suggest_due_ms_) {
        suggest_due_ms_ = 0.0;
        fetch_suggestions(ui, suggest_text_);
    }
    if (suggest_loading_ && suggest_started_ms_ > 0.0 &&
        (ui.now_ms() - suggest_started_ms_) >= search_tokens::kSuggestShimmerDelayMs) {
        suggest_started_ms_ = 0.0;
        rebuild_panel();
    }
    // Pointer near top/bottom edge of panel auto-scrolls smoothly (like Episode sidebar).
    if (panel_box_ && panel_box_->visible() && panel_scroll_ && ui.pointer_active()) {
        const wnk::Point pt = ui.pointer_position();
        const wnk::Rect pf = panel_box_->frame();
        if (pf.contains(pt)) {
            constexpr float kEdge = 48.0f;
            if (pt.y < pf.y + kEdge) panel_scroll_->scroll_to(panel_scroll_->scroll_offset().y - 340.0f * dt, true);
            else if (pt.y > pf.bottom() - kEdge) panel_scroll_->scroll_to(panel_scroll_->scroll_offset().y + 340.0f * dt, true);
        }
    }
}

void SearchScreen::fetch_suggestions(Ui &ui, const std::string &text) {
    suggest_cancel_.cancel();
    suggest_cancel_ = wnk::async::CancellationSource();
    const uint64_t tok = ++suggest_token_;
    suggest_error_ = false;

    const std::string url = search::suggestions_url(text);
    if (url.empty()) {
        suggest_loading_ = false;
        suggest_titles_.clear();
        rebuild_panel();
        return;
    }
    if (const auto *cached = suggest_cache_.find(text)) {
        suggest_loading_ = false;
        suggest_titles_ = *cached;
        rebuild_panel();
        return;
    }
    if (s_.http == nullptr) return;
    suggest_loading_ = true;
    suggest_started_ms_ = ui.now_ms();
    wnk::net::HttpRequest req;
    req.url = url;
    req.timeout_ms = 10000;
    req.max_response_bytes = 1u << 20;
    const bool sent = s_.http->send(
        req, suggest_cancel_.token(), life_.weak(), [this, text, tok](wnk::net::HttpResponse res) {
            if (tok != suggest_token_) return;
            suggest_loading_ = false;
            suggest_started_ms_ = 0.0;
            if (!res.ok()) {
                suggest_error_ = true;
                suggest_titles_.clear();
                rebuild_panel();
                return;
            }
            auto titles = search::parse_suggestions(res.body);
            suggest_cache_.put(text, titles);
            if (normalize_query(field_->text()) != text || !query_.empty()) return;
            suggest_titles_ = std::move(titles);
            rebuild_panel();
        });
    if (!sent) {
        suggest_loading_ = false;
        suggest_error_ = true;
        rebuild_panel();
    }
}

void SearchScreen::clear_suggestions() {
    suggest_due_ms_ = 0.0;
    suggest_started_ms_ = 0.0;
    suggest_loading_ = false;
    suggest_error_ = false;
    ++suggest_token_;
    suggest_cancel_.cancel();
    suggest_cancel_ = wnk::async::CancellationSource();
    suggest_titles_.clear();
}

void SearchScreen::rebuild_panel() {
    if (!panel_content_) return;
    panel_content_->clear_children();
    first_panel_focus_ = nullptr;

    const std::string q = field_ ? normalize_query(field_->text()) : std::string();
    const auto all_recents = load_history();

    std::vector<std::string> recents;
    for (const auto &r : all_recents) {
        if (q.empty() || starts_with_ci(r, q)) recents.push_back(r);
    }

    // Deduplicate recommendations against all recents (case-insensitive).
    std::vector<std::string> recs;
    for (const auto &t : suggest_titles_) {
        const bool in_recent =
            std::any_of(all_recents.begin(), all_recents.end(), [&](const std::string &r) { return equals_ci(r, t); });
        if (!in_recent) recs.push_back(t);
    }

    float est_h = 46.0f;  // top+bottom panel padding (24 + 22)
    auto add_h = [&](float h) { est_h += h + 10.0f; };

    // ---- Recent searches section -------------------------------------------------------------------
    if (!recents.empty()) {
        auto &hdr = panel_content_->add<wnk::ui::Row>(kActionGap);
        hdr.set_width(Dim::fill());
        hdr.set_align(Align::Stretch, Align::Center);
        auto &hl = hdr.add<Label>("Recent searches");
        hl.set_bold(true).set_font_size(24.0f).set_color(theme::Color::hex(0xFFFFFFCC));
        hl.set_width(Dim::fill());
        auto &bin = hdr.add<PlainIconButton>("trash", "Clear recent searches", 24.0f,
                                             [this](Ui &u) { clear_history(u); });
        bin.name = "search.history.clear";
        add_h(44.0f);

        panel_content_->add<PanelRule>();
        add_h(2.0f);

        for (size_t i = 0; i < recents.size(); ++i) {
            const std::string item = recents[i];
            auto &row = panel_content_->add<wnk::ui::Row>(kActionGap);
            row.set_width(Dim::fill());
            row.set_align(Align::Stretch, Align::Center);

            auto &title_btn = row.add<PanelRowTitleButton>(item, [this, item](Ui &u) {
                field_->set_text(item);
                if (clear_text_btn_) clear_text_btn_->set_visible(true);
                search(u, item);
            });
            title_btn.name = "search.recent." + std::to_string(i);
            if (!first_panel_focus_) first_panel_focus_ = &title_btn;

            auto &pen = row.add<PlainIconButton>("pencil", "Edit " + item, 22.0f, [this, item](Ui &u) {
                field_->set_text(item);
                if (clear_text_btn_) clear_text_btn_->set_visible(true);
                text_changed(u, item);
                u.focus(field_);
            });
            pen.name = "search.recent.edit." + std::to_string(i);

            auto &del = row.add<PlainIconButton>("close", "Delete " + item, 22.0f, [this, item, i](Ui &u) {
                delete_history_item(u, item, i);
            });
            del.name = "search.recent.del." + std::to_string(i);
            add_h(44.0f);
        }
    }

    // ---- Recommendations section -------------------------------------------------------------------
    if (!q.empty()) {
        auto &hdr = panel_content_->add<wnk::ui::Row>(0.0f);
        hdr.set_width(Dim::fill());
        hdr.set_padding({0, recents.empty() ? 0.0f : 12.0f, 0, 0});
        hdr.add<Label>("Recommendations").set_bold(true).set_font_size(24.0f).set_color(theme::Color::hex(0xFFFFFFCC));
        add_h(recents.empty() ? 34.0f : 46.0f);
        panel_content_->add<PanelRule>();
        add_h(2.0f);

        if (!recs.empty()) {
            for (size_t i = 0; i < recs.size(); ++i) {
                const std::string title = recs[i];
                auto &row = panel_content_->add<wnk::ui::Row>(kActionGap);
                row.set_width(Dim::fill());
                row.set_align(Align::Stretch, Align::Center);

                auto &title_btn = row.add<PanelRowTitleButton>(title, [this, title](Ui &u) {
                    field_->set_text(title);
                    if (clear_text_btn_) clear_text_btn_->set_visible(true);
                    search(u, title);
                });
                title_btn.name = "search.rec." + std::to_string(i);
                if (!first_panel_focus_) first_panel_focus_ = &title_btn;

                auto &pen = row.add<PlainIconButton>("pencil", "Edit " + title, 22.0f, [this, title](Ui &u) {
                    field_->set_text(title);
                    if (clear_text_btn_) clear_text_btn_->set_visible(true);
                    text_changed(u, title);
                    u.focus(field_);
                });
                pen.name = "search.rec.edit." + std::to_string(i);
                add_h(44.0f);
            }
        } else if (suggest_loading_) {
            panel_content_->add<ShimmerLine>(0.55f);
            panel_content_->add<ShimmerLine>(0.42f);
            panel_content_->add<ShimmerLine>(0.64f);
            add_h(102.0f);
        } else if (suggest_error_ || suggest_due_ms_ <= 0.0) {
            auto &empty = panel_content_->add<Label>("No suggestions");
            empty.set_color(theme::Color::hex(0xFFFFFFB3)).set_font_size(24.0f);
            add_h(36.0f);
        }
    } else if (recents.empty()) {
        auto &empty = panel_content_->add<Label>("Start typing to search");
        empty.set_color(theme::Color::hex(0xFFFFFFB3)).set_font_size(26.0f);
        add_h(36.0f);
    }

    if (auto *sp = dynamic_cast<SearchSquirclePanel *>(panel_box_)) {
        sp->set_target_height(est_h, lightweight_slide_);
    }
}

void SearchScreen::update_status() {
    if (query_.empty()) {
        status_->set_text("");
        status_->set_visible(false);
        return;
    }
    status_->set_visible(true);
    size_t results = 0;
    for (const auto &g : groups_) results += g->items.size();
    std::string text;
    if (!running_.empty()) {
        std::string names;
        for (auto &kv : running_) names += (names.empty() ? "" : ", ") + kv.second;
        text = "Searching " + std::to_string(running_.size()) + " of " + std::to_string(asked_) + " sources: " + names;
    } else if (results == 0) {
        text = "Nothing found for “" + query_ + "”.";
    } else {
        text = std::to_string(results) + " results from " + std::to_string(groups_.size()) + " of " +
               std::to_string(asked_) + (asked_ == 1 ? " source." : " sources.");
    }
    if (!failed_.empty()) {
        bool same = true;
        for (auto &f : failed_) same = same && f.second == failed_.front().second;
        std::string names;
        for (auto &f : failed_) names += (names.empty() ? "" : ", ") + f.first;
        text += "  ·  No answer from " + names;
        if (same && !failed_.front().second.empty()) text += " (" + failed_.front().second + ")";
    }
    if (skipped_ > 0) {
        text += "  ·  " + std::to_string(skipped_) + (skipped_ == 1 ? " source" : " sources") +
                " skipped by the type and language filters";
    }
    status_->set_text(text);
}

void SearchScreen::search(Ui &ui, const std::string &raw) {
    const std::string q = normalize_query(raw);
    if (q.empty()) {
        if (auto *sb = dynamic_cast<SearchBarContainer *>(search_bar_)) sb->trigger_shake(ui.now_ms());
        return;
    }
    if (field_) {
        field_->set_text(q);
        ui.end_text_input(field_);
    }
    if (clear_text_btn_) clear_text_btn_->set_visible(true);
    clear_suggestions();
    cancel();
    failed_.clear();
    for (auto &g : groups_) {
        results_->remove_child(g->title);
        results_->remove_child(g->rail);
    }
    groups_.clear();

    if (search::code_points(q) <= 1) {
        query_.clear();
        show_results_mode(false);
        rebuild_panel();
        return;
    }

    query_ = q;
    save_history_query(q);
    show_results_mode(true);

    const auto selected_types = settings::get_set(*s_.settings, settings::kSearchTypes, settings::default_chip_types());
    const auto active = settings::search_providers(s_.plugins->providers(), settings::read_filters(*s_.settings),
                                                   selected_types);
    asked_ = active.size();
    skipped_ = s_.plugins->providers().size() - std::min(active.size(), s_.plugins->providers().size());
    WNK_LOGI(kCat, "search: %zu of %zu sources", active.size(), s_.plugins->providers().size());

    for (const std::string &provider : active) {
        auto items = std::make_shared<std::vector<runtime::SearchResult>>();
        auto empty = std::make_shared<bool>(false);
        auto id = std::make_shared<runtime::RuntimeClient::RequestId>(0);
        *id = s_.runtime->request(
            {{"op", "search"}, {"provider", provider}, {"query", q}, {"limit", 60}},
            [items, empty](const nlohmann::json &e) {
                const std::string ev = e.value("event", "");
                if (ev == "result") items->push_back(runtime::parse_search_result(e));
                else if (ev == "empty" || ev == "unsupported") *empty = true;
            },
            core::guarded(life_.weak(), [this, provider, items, empty, id, q](bool ok, const std::string &error) {
                running_.erase(*id);
                if (q != query_) return;
                if (!ok && items->empty() && !*empty) failed_.emplace_back(provider, error);
                if (!items->empty()) {
                    const bool first_group = groups_.empty();
                    auto g = std::make_unique<Group>();
                    g->provider = provider;
                    g->items = std::move(*items);
                    g->title = &results_->add<Label>(provider + "   " + std::to_string(g->items.size()) + " results");
                    g->title->set_bold(true).set_font_size(theme::kHeadline);
                    g->rail = &results_->add<EdgeScrollRail>(kCell, 24);
                    g->rail->set_edge_scroll_enabled(!lightweight_slide_);
                    g->rail->set_width(Dim::fill()).set_height(Dim::fixed(kCell.h + 40));
                    Group *raw_g = g.get();
                    g->rail->set_items(raw_g->items.size(), [raw_g](Ui &, size_t i) {
                        const auto &it = raw_g->items[i];
                        auto card = std::make_unique<PosterCard>(it.name, it.poster_url,
                                                                 it.year > 0 ? std::to_string(it.year) : std::string());
                        card->image_aspect = 1.5f;
                        return card;
                    });
                    g->rail->on_activate = [this, raw_g](Ui &u, size_t i) {
                        if (i < raw_g->items.size()) s_.router->open_details(u, raw_g->provider, raw_g->items[i]);
                    };
                    if (first_group && this->ui() && s_.router->nav().top() != nullptr) {
                        this->ui()->focus(g->rail);
                    }
                    groups_.push_back(std::move(g));
                }
                update_status();
            }));
        if (*id != 0) running_[*id] = provider;
    }
    if (s_.plugins->providers().empty()) {
        status_->set_visible(true);
        status_->set_text("No sources are loaded. Install plugins in Settings › Extensions.");
        return;
    }
    if (active.empty()) {
        status_->set_visible(true);
        status_->set_text("No source matches the provider languages and media types chosen in Settings.");
        return;
    }
    update_status();
}

}  // namespace csweb::ui
