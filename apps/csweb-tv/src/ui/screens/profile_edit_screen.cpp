// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/profile_edit_screen.hpp"

#include "ui/theme/player_tokens.hpp"
#include "ui/theme/theme.hpp"
#include "ui/widgets/glass.hpp"
#include "ui/widgets/glass_dialog.hpp"
#include "ui/widgets/glow_controls.hpp"
#include "ui/widgets/hero_backdrop_service.hpp"
#include "ui/widgets/icons.hpp"
#include "ui/widgets/pill_button.hpp"
#include "ui/widgets/profile_avatar.hpp"

#include "wnk/log.hpp"
#include "wnk/ui/ui.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>

namespace csweb::ui {

using namespace wnk::ui;

namespace {

constexpr const char *kCat = "csweb";
constexpr int kVisibleIcons = 8;
constexpr float kCircleSize = 86.0f;
constexpr float kCircleGap = 14.0f;
constexpr float kArrowW = 36.0f;
constexpr float kPreviewSize = 210.0f;
constexpr double kArrowHoverDwellMs = 250.0;
constexpr double kArrowHoverRepeatMs = 400.0;

// Shared POPUP B lockout state per profile key_index (5 wrong attempts => 30s lockout).
struct LockoutState {
    int wrong_attempts = 0;
    double locked_until_ms = 0.0;
};

LockoutState &lockout_for(int key_index) {
    static std::map<int, LockoutState> map;
    return map[key_index];
}

// Floating white label with subtle drop shadow.
class ShadowLabel : public View {
 public:
    ShadowLabel(std::string text, float size, wnk::render::Color color = theme::Color::hex(0xFFFFFFFF))
        : text_(std::move(text)), size_(size), color_(color) {}

 protected:
    wnk::Size measure_content(Ui &ui, wnk::Size) override {
        auto &r = ui.renderer();
        const wnk::render::TextStyle ts{ui.theme().bold, size_, color_};
        return {r.measure_text(ts, text_) + 4.0f, r.line_height(ts) + 4.0f};
    }

    void draw(Ui &ui) override {
        if (text_.empty()) return;
        auto &r = ui.renderer();
        const wnk::Rect f = frame();
        const wnk::render::TextStyle sh{ui.theme().bold, size_,
                                        ui.fade(theme::Color::hex(0x000000FF).with_alpha(0.50f))};
        const wnk::render::TextStyle fg{ui.theme().bold, size_, ui.fade(color_)};
        const float y = f.y + r.ascent(fg);
        r.draw_text(sh, {f.x, y + 2.0f}, text_);
        r.draw_text(fg, {f.x, y}, text_);
    }

 private:
    std::string text_;
    float size_;
    wnk::render::Color color_;
};

// Pill-shaped Name input using CLEAR-HISTORY BUTTON frosted style (player_tokens::panel_style()).
class PillFrostedTextField : public GlowTextField {
 public:
    explicit PillFrostedTextField(std::string placeholder) : GlowTextField(std::move(placeholder)) {
        set_chromeless(true);
        set_width(Dim::fill());
        set_height(Dim::fixed(56.0f));
        set_padding({28.0f, 12.0f, 28.0f, 12.0f});
    }

 protected:
    void update(Ui &ui, float dt) override {
        GlowTextField::update(ui, dt);
        const float target = ui.is_focused(this) ? 1.0f : 0.0f;
        focus_t_ += (target - focus_t_) * std::min(1.0f, dt / 0.18f);
    }

    void draw(Ui &ui) override {
        const wnk::Rect base = frame();
        const float s = 1.0f + 0.01f * focus_t_;
        const float nw = base.w * s, nh = base.h * s;
        const wnk::Rect f{base.x + (base.w - nw) * 0.5f, base.y + (base.h - nh) * 0.5f - 2.0f * focus_t_, nw, nh};
        const float rad = f.h * 0.5f;
        auto &r = ui.renderer();
        r.fill_rect({f.x - 3, f.y + 4, f.w + 6, f.h + 6},
                    ui.fade(theme::Color::hex(0x000000FF).with_alpha(0.16f + 0.16f * focus_t_)), rad + 3);
        surface_.draw(ui, f, rad, player_tokens::panel_style(), ui.alpha(), {}, glass::scroll_shift(*this));
        if (ui.is_focused(this)) {
            r.stroke_rect(f, ui.fade(theme::Color::hex(0xFFFFFFFF)), 2.5f, rad);
        }
        GlowTextField::draw(ui);
    }

 private:
    float focus_t_ = 0.0f;
    glass::Surface surface_;
};

// Plain "<" / ">" chevron arrow (no background/border, soft drop shadow, hover scale 1.15 + dwell auto-scroll).
class PlainArrowButton : public View {
 public:
    PlainArrowButton(std::string icon_name, std::string label, ClickHandler on_step)
        : on_step_(std::move(on_step)) {
        set_focusable(true);
        set_focus_ring(false);
        accessible_label = std::move(label);
        icon_ = &add<IconView>(icon_url(icon_name));
    }

    void set_active(bool active) {
        active_ = active;
        set_focusable(active);
        set_enabled(active);
        icon_->set_visible(active);
        if (!active) {
            hovering_ = false;
            dwell_ms_ = 0.0;
        }
    }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size) override { return {kArrowW, kCircleSize}; }

    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (!active_ || e.action != wnk::input::Action::Confirm || !on_step_) return false;
        if (e.phase == wnk::input::Phase::Press) on_step_(ui);
        return true;
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        if (!active_) return;
        const bool focused = ui.is_focused(this);
        hover_t_ += ((focused ? 1.0f : 0.0f) - hover_t_) * std::min(1.0f, dt / 0.16f);

        bool ptr_over = false;
        if (ui.pointer_active()) {
            const wnk::Point pt = ui.pointer_position();
            const wnk::Rect f = frame();
            ptr_over = pt.x >= f.x - 16.0f && pt.x <= f.right() + 16.0f && pt.y >= f.y && pt.y <= f.bottom();
        }
        if (ptr_over) {
            if (!hovering_) {
                hovering_ = true;
                dwell_ms_ = 0.0;
                stepped_first_ = false;
            } else {
                dwell_ms_ += static_cast<double>(dt) * 1000.0;
                if (!stepped_first_ && dwell_ms_ >= kArrowHoverDwellMs) {
                    stepped_first_ = true;
                    dwell_ms_ = 0.0;
                    if (on_step_) on_step_(ui);
                } else if (stepped_first_ && dwell_ms_ >= kArrowHoverRepeatMs) {
                    dwell_ms_ = 0.0;
                    if (on_step_) on_step_(ui);
                }
            }
        } else {
            hovering_ = false;
            dwell_ms_ = 0.0;
            stepped_first_ = false;
        }
    }

    void layout_content(Ui &ui, const wnk::Rect &c) override {
        if (!icon_) return;
        const float s = 1.0f + 0.15f * hover_t_;
        const float sz = 28.0f * s;
        icon_->layout(ui, {c.x + (c.w - sz) * 0.5f, c.y + (c.h - sz) * 0.5f, sz, sz});
    }

    void draw(Ui &ui) override {
        if (!active_) return;
        if (hover_t_ > 0.01f) {
            const wnk::Rect c = frame();
            const float r = 18.0f;
            ui.renderer().fill_rect({c.x + c.w * 0.5f - r, c.y + c.h * 0.5f - r + 2.0f, r * 2.0f, r * 2.0f},
                                    ui.fade(theme::Color::hex(0x000000FF).with_alpha(0.28f * hover_t_)), r);
        }
    }

 private:
    ClickHandler on_step_;
    IconView *icon_ = nullptr;
    bool active_ = true;
    bool hovering_ = false;
    bool stepped_first_ = false;
    double dwell_ms_ = 0.0;
    float hover_t_ = 0.0f;
};

// Selectable circular avatar item for Page 2 ("Art:" and "Initials:" rows).
class AvatarOptionCircle : public View {
 public:
    AvatarOptionCircle(profiles::AvatarType type, int art_id, int initials_color, std::string initials,
                       ClickHandler on_click, std::function<void(Ui &)> on_focus_cb = {})
        : type_(type), art_id_(art_id), initials_color_(initials_color), initials_(std::move(initials)),
          on_click_(std::move(on_click)), on_focus_cb_(std::move(on_focus_cb)) {
        set_focusable(true);
        set_focus_ring(false);
        check_icon_ = &add<IconView>(icon_url("check", true));
        check_icon_->set_visible(false);
    }

    void set_selected(bool on) {
        selected_ = on;
        if (check_icon_) check_icon_->set_visible(on);
    }

    void set_initials(std::string s) { initials_ = std::move(s); }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size) override { return {kCircleSize + 10.0f, kCircleSize + 10.0f}; }

    void on_focus_changed(Ui &ui, bool focused) override {
        View::on_focus_changed(ui, focused);
        if (focused && on_focus_cb_) on_focus_cb_(ui);
    }

    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (e.action != wnk::input::Action::Confirm || !on_click_) return false;
        if (e.phase == wnk::input::Phase::Press) on_click_(ui);
        return true;
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        const bool focused = ui.is_focused(this);
        hover_t_ += ((focused ? 1.0f : 0.0f) - hover_t_) * std::min(1.0f, dt / 0.18f);
        sel_t_ += ((selected_ ? 1.0f : 0.0f) - sel_t_) * std::min(1.0f, dt / 0.18f);
    }

    void layout_content(Ui &ui, const wnk::Rect &c) override {
        if (!check_icon_) return;
        const float b = 24.0f;
        const float cx = c.x + c.w * 0.5f, cy = c.y + c.h * 0.5f;
        const float r_disc = kCircleSize * 0.5f;
        const float bx = cx + r_disc * 0.68f - b * 0.5f;
        const float by = cy + r_disc * 0.68f - b * 0.5f;
        check_icon_->layout(ui, {bx + 4, by + 4, b - 8, b - 8});
    }

    void draw(Ui &ui) override {
        const wnk::Rect f = frame();
        const bool focused = ui.is_focused(this);
        const float s = 1.0f + std::max(0.05f * sel_t_, 0.06f * hover_t_);
        const float d = kCircleSize * s, rad = d * 0.5f;
        const float cx = f.x + f.w * 0.5f;
        const float cy = f.y + f.h * 0.5f - 2.0f * hover_t_;
        const wnk::Rect disc{cx - rad, cy - rad, d, d};
        auto &r = ui.renderer();
        const float sh_a = 0.20f + 0.22f * hover_t_;
        r.fill_rect({disc.x - 3, disc.y + 4, disc.w + 6, disc.h + 6},
                    ui.fade(theme::Color::hex(0x000000FF).with_alpha(sh_a)), rad + 3);
        draw_avatar_disc(ui, disc, type_, art_id_, initials_color_, initials_, kCircleSize * 0.38f * s);
        if (selected_ || focused) {
            r.stroke_rect({disc.x - 3, disc.y - 3, disc.w + 6, disc.h + 6}, ui.fade(theme::Color::hex(0xFFFFFFFF)),
                          3.0f, rad + 3);
        }
        if (selected_) {
            const float b = 24.0f;
            const float bx = cx + rad * 0.68f - b * 0.5f;
            const float by = cy + rad * 0.68f - b * 0.5f;
            r.fill_rect({bx, by, b, b}, ui.fade(theme::Color::hex(0xFFFFFFFF)), b * 0.5f);
        }
    }

 private:
    profiles::AvatarType type_;
    int art_id_;
    int initials_color_;
    std::string initials_;
    ClickHandler on_click_;
    std::function<void(Ui &)> on_focus_cb_;
    IconView *check_icon_ = nullptr;
    bool selected_ = false;
    float hover_t_ = 0.0f;
    float sel_t_ = 0.0f;
};

// True iOS-style switch (72x44px): OFF = #E5E5EA track + distinct white knob; ON = #34C759 green + white knob.
class IosPinToggle : public View {
 public:
    IosPinToggle(bool initial, std::function<void(Ui &, bool)> on_change)
        : on_(initial), pos_t_(initial ? 1.0f : 0.0f), on_change_(std::move(on_change)) {
        set_focusable(true);
        set_focus_ring(false);
    }

    void set_value(bool on) {
        on_ = on;
        WNK_LOGI(kCat, "profile_edit: toggle set_value=%d", on_ ? 1 : 0);
    }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size) override { return {76.0f, 48.0f}; }

    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (e.action != wnk::input::Action::Confirm) return false;
        if (e.phase == wnk::input::Phase::Press) {
            on_ = !on_;
            WNK_LOGI(kCat, "profile_edit: toggle pressed -> on=%d", on_ ? 1 : 0);
            if (on_change_) on_change_(ui, on_);
        }
        return true;
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        const float step = std::min(1.0f, dt / 0.25f);
        pos_t_ += ((on_ ? 1.0f : 0.0f) - pos_t_) * step;
        focus_t_ += ((ui.is_focused(this) ? 1.0f : 0.0f) - focus_t_) * step;
    }

    void draw(Ui &ui) override {
        const wnk::Rect base{frame().x + 2.0f, frame().y + 2.0f, 72.0f, 44.0f};
        const float s = 1.0f + 0.05f * focus_t_;
        const float nw = base.w * s, nh = base.h * s;
        const wnk::Rect f{base.x + (base.w - nw) * 0.5f, base.y + (base.h - nh) * 0.5f, nw, nh};
        const float rad = f.h * 0.5f;
        auto &r = ui.renderer();

        // Track fades smoothly between #E5E5EA (229,229,234) and iOS green #34C759 (52,199,89).
        // wnk::render::Color fields are normalized 0.0f..1.0f floats.
        const float cr = (229.0f + (52.0f - 229.0f) * pos_t_) / 255.0f;
        const float cg = (229.0f + (199.0f - 229.0f) * pos_t_) / 255.0f;
        const float cb = (234.0f + (89.0f - 234.0f) * pos_t_) / 255.0f;

        if (ui.is_focused(this)) {
            r.stroke_rect({f.x - 4, f.y - 4, f.w + 8, f.h + 8}, ui.fade(theme::Color::hex(0xFFFFFFFF)), 2.5f, rad + 4);
        }
        r.fill_rect(f, ui.fade(theme::Color{cr, cg, cb, 1.0f}), rad);
        r.stroke_rect(f, ui.fade(theme::Color::hex(0x00000033)), 1.5f, rad);

        const float pad = 3.5f * s;
        const float ks = f.h - pad * 2.0f;
        const float kx = f.x + pad + (f.w - pad * 2.0f - ks) * pos_t_;
        r.fill_rect({kx - 1.0f, f.y + pad + 2.0f, ks + 2.0f, ks + 2.0f},
                    ui.fade(theme::Color::hex(0x00000048)), ks * 0.5f + 1.0f);
        r.fill_rect({kx, f.y + pad, ks, ks}, ui.fade(theme::Color::hex(0xFFFFFFFF)), ks * 0.5f);
    }

 private:
    bool on_;
    float pos_t_;
    float focus_t_ = 0.0f;
    std::function<void(Ui &, bool)> on_change_;
};

// Small text link "Reset PIN?" below Lock Account row (brightens & scales on hover/focus).
class ResetPinLink : public View {
 public:
    explicit ResetPinLink(ClickHandler on_click) : on_click_(std::move(on_click)) {
        set_focusable(true);
        set_focus_ring(false);
        accessible_label = "Reset PIN?";
    }

 protected:
    wnk::Size measure_content(Ui &ui, wnk::Size) override {
        const wnk::render::TextStyle ts{ui.theme().bold, 22.0f, theme::Color::hex(0xFFFFFFFF)};
        return {ui.renderer().measure_text(ts, "Reset PIN?") + 12.0f, ui.renderer().line_height(ts) + 8.0f};
    }

    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (e.action != wnk::input::Action::Confirm || !on_click_) return false;
        if (e.phase == wnk::input::Phase::Press) on_click_(ui);
        return true;
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        const float target = ui.is_focused(this) ? 1.0f : 0.0f;
        hover_t_ += (target - hover_t_) * std::min(1.0f, dt / 0.18f);
    }

    void draw(Ui &ui) override {
        auto &r = ui.renderer();
        const wnk::Rect f = frame();
        const float sz = 22.0f * (1.0f + 0.08f * hover_t_);
        const float alpha = 0.78f + 0.22f * hover_t_;
        const wnk::render::TextStyle sh{ui.theme().bold, sz,
                                        ui.fade(theme::Color::hex(0x000000FF).with_alpha(0.35f + 0.35f * hover_t_))};
        const wnk::render::TextStyle fg{ui.theme().bold, sz,
                                        ui.fade(theme::Color::hex(0xFFFFFFFF).with_alpha(alpha))};
        const float y = f.y + 4.0f + r.ascent(fg) - 1.5f * hover_t_;
        r.draw_text(sh, {f.x, y + 2.0f}, "Reset PIN?");
        r.draw_text(fg, {f.x, y}, "Reset PIN?");
    }

 private:
    ClickHandler on_click_;
    float hover_t_ = 0.0f;
};

// Live Preview circle + name on the right side of Page 2 (non-focusable).
class PreviewAvatarView : public View {
 public:
    PreviewAvatarView() { set_focusable(false); }

    void set_state(profiles::AvatarType type, int art_id, int initials_color, const std::string &display_name,
                   const std::string &initials_str) {
        type_ = type;
        art_id_ = art_id;
        initials_color_ = initials_color;
        display_name_ = display_name;
        initials_ = initials_str;
    }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size) override { return {kPreviewSize + 40.0f, kPreviewSize + 72.0f}; }

    void draw(Ui &ui) override {
        auto &r = ui.renderer();
        const wnk::Rect f = frame();
        const float cx = f.x + f.w * 0.5f;
        const float rad = kPreviewSize * 0.5f;
        const wnk::Rect disc{cx - rad, f.y + 6.0f, kPreviewSize, kPreviewSize};

        r.fill_rect({disc.x - 4, disc.y + 6, disc.w + 8, disc.h + 8},
                    ui.fade(theme::Color::hex(0x000000FF).with_alpha(0.32f)), rad + 4);
        draw_avatar_disc(ui, disc, type_, art_id_, initials_color_, initials_, kPreviewSize * 0.38f);
        r.stroke_rect({disc.x - 2, disc.y - 2, disc.w + 4, disc.h + 4},
                      ui.fade(theme::Color::hex(0xFFFFFF40)), 2.0f, rad + 2);

        const bool has_name = !display_name_.empty();
        const std::string &shown = has_name ? display_name_ : std::string("Name");
        const float alpha = has_name ? 1.0f : 0.55f;
        const wnk::render::TextStyle sh{ui.theme().bold, 30.0f,
                                        ui.fade(theme::Color::hex(0x000000FF).with_alpha(0.45f * alpha))};
        const wnk::render::TextStyle fg{ui.theme().bold, 30.0f,
                                        ui.fade(theme::Color::hex(0xFFFFFFFF).with_alpha(alpha))};
        const float tw = r.measure_text(fg, shown);
        const float ny = disc.bottom() + 20.0f + r.ascent(fg);
        r.draw_text(sh, {cx - tw * 0.5f, ny + 2.0f}, shown);
        r.draw_text(fg, {cx - tw * 0.5f, ny}, shown);
    }

 private:
    profiles::AvatarType type_ = profiles::AvatarType::Initials;
    int art_id_ = 1;
    int initials_color_ = 0;
    std::string display_name_;
    std::string initials_;
};

// POPUP B dots view with short horizontal shake on mismatch/wrong passcode.
class PasscodeDots : public View {
 public:
    PasscodeDots() { set_focusable(false); }
    void set_count(size_t n) { count_ = std::min<size_t>(n, 4); }
    void trigger_shake(double now_ms) { shake_until_ms_ = now_ms + 360.0; }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size) override { return {180.0f, 38.0f}; }

    void draw(Ui &ui) override {
        auto &r = ui.renderer();
        const wnk::Rect f = frame();
        float dx = 0.0f;
        const double rem = shake_until_ms_ - ui.now_ms();
        if (rem > 0.0) {
            const float prog = static_cast<float>(rem / 360.0);
            dx = std::sin(prog * 25.0f) * 14.0f * prog;
        }
        const float dot = 22.0f, gap = 22.0f;
        const float total = 4.0f * dot + 3.0f * gap;
        float x = f.x + (f.w - total) * 0.5f + dx;
        const float y = f.y + (f.h - dot) * 0.5f;
        for (size_t i = 0; i < 4; ++i) {
            const wnk::Rect d{x, y, dot, dot};
            if (i < count_) r.fill_rect(d, ui.fade(theme::Color::hex(0xFFFFFFFF)), dot * 0.5f);
            else r.stroke_rect(d, ui.fade(theme::Color::hex(0xFFFFFF99)), 2.0f, dot * 0.5f);
            x += dot + gap;
        }
    }

 private:
    size_t count_ = 0;
    double shake_until_ms_ = 0.0;
};

int digit_from_key_event(const wnk::input::KeyEvent &k) {
    if (k.keycode >= '0' && k.keycode <= '9') return k.keycode - '0';
    if (k.scancode >= 30 && k.scancode <= 38) return (k.scancode - 30) + 1;
    if (k.scancode == 39) return 0;
    if (k.scancode >= 89 && k.scancode <= 97) return (k.scancode - 89) + 1;
    if (k.scancode == 98) return 0;
    return -1;
}

class PinPopupDialog : public GlassDialog {
 public:
    using VerifyFn = std::function<bool(const std::string &pin, std::string &error_msg)>;
    using SuccessFn = std::function<void(Ui &)>;

    PinPopupDialog(std::string title, int lock_key, bool set_mode, VerifyFn on_verify, SuccessFn on_success)
        : GlassDialog(std::move(title)), lock_key_(lock_key), set_mode_(set_mode),
          on_verify_(std::move(on_verify)), on_success_(std::move(on_success)) {
        set_panel_width(640.0f);

        auto &col = body().add<Column>(18);
        col.set_width(Dim::fill());
        col.set_align(Align::Center, Align::Start);

        dots_ = &col.add<PasscodeDots>();
        dots_->set_align(Align::Center, Align::Start);

        status_ = &col.add<Label>("");
        status_->set_color(theme::Color::hex(0xFFB4B4FF)).set_font_size(24.0f);
        status_->set_align(Align::Center, Align::Start);

        auto &grid = col.add<Grid>(3, 14);
        grid.set_align(Align::Center, Align::Start);
        auto add_key = [&](const std::string &lbl, const std::string &icon, ClickHandler fn) -> PillButton & {
            auto &b = grid.add<PillButton>(lbl, icon, PillButton::Style::Glass, std::move(fn), 62.0f);
            b.set_outline_style(true);
            b.set_width(Dim::fixed(148.0f));
            return b;
        };
        for (int d = 1; d <= 9; ++d) {
            auto &b = add_key(std::to_string(d), "", [this, d](Ui &u) { push_digit(u, static_cast<char>('0' + d)); });
            digit_btns_[static_cast<size_t>(d)] = &b;
            if (d == 1) first_key_ = &b;
        }
        add_key("Clear", "", [this](Ui &) { clear_digits(); });
        digit_btns_[0] = &add_key("0", "", [this](Ui &u) { push_digit(u, '0'); });
        backspace_btn_ = &add_key("", "backspace", [this](Ui &) { pop_digit(); });

        add_outline_button("Cancel", {}, false);
    }

    View *first_key() const { return first_key_; }

 protected:
    void update(Ui &ui, float dt) override {
        GlassDialog::update(ui, dt);
        if (!set_mode_ && lock_key_ >= 0) {
            auto &st = lockout_for(lock_key_);
            const double rem = st.locked_until_ms - ui.now_ms();
            if (rem > 0.0) {
                const int secs = static_cast<int>(std::ceil(rem / 1000.0));
                status_->set_text("Too many wrong attempts. Try again in " + std::to_string(secs) + "s.");
            } else if (st.locked_until_ms > 0.0) {
                st.locked_until_ms = 0.0;
                st.wrong_attempts = 0;
                status_->set_text("");
            }
        }
    }

    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (e.phase == wnk::input::Phase::Press) {
            const int d = digit_from_key_event(e.source);
            if (d >= 0 && d <= 9) {
                if (digit_btns_[static_cast<size_t>(d)]) digit_btns_[static_cast<size_t>(d)]->trigger_press(ui.now_ms());
                push_digit(ui, static_cast<char>('0' + d));
                return true;
            }
            const auto ek = wnk::input::edit_key_from(e.source);
            if (ek == wnk::input::EditKey::Backspace || ek == wnk::input::EditKey::Delete) {
                if (backspace_btn_) backspace_btn_->trigger_press(ui.now_ms());
                pop_digit();
                return true;
            }
            if (ek == wnk::input::EditKey::Clear) {
                clear_digits();
                return true;
            }
        }
        return GlassDialog::on_action(ui, e);
    }

 private:
    void clear_digits() {
        entered_.clear();
        dots_->set_count(0);
    }

    void pop_digit() {
        if (entered_.empty()) return;
        entered_.pop_back();
        dots_->set_count(entered_.size());
    }

    void push_digit(Ui &ui, char d) {
        if (!set_mode_ && lock_key_ >= 0) {
            auto &st = lockout_for(lock_key_);
            if (ui.now_ms() < st.locked_until_ms) {
                dots_->trigger_shake(ui.now_ms());
                return;
            }
        }
        if (entered_.size() >= 4) return;
        entered_.push_back(d);
        dots_->set_count(entered_.size());
        if (entered_.size() == 4) {
            const std::string attempt = entered_;
            clear_digits();
            std::string err;
            if (on_verify_ && on_verify_(attempt, err)) {
                if (!set_mode_ && lock_key_ >= 0) {
                    auto &st = lockout_for(lock_key_);
                    st.wrong_attempts = 0;
                    st.locked_until_ms = 0.0;
                }
                auto cb = std::move(on_success_);
                dismiss(ui);
                if (cb) cb(ui);
                return;
            }
            dots_->trigger_shake(ui.now_ms());
            if (!set_mode_ && lock_key_ >= 0) {
                auto &st = lockout_for(lock_key_);
                ++st.wrong_attempts;
                if (st.wrong_attempts >= 5) {
                    st.locked_until_ms = ui.now_ms() + 30000.0;
                    status_->set_text("Too many wrong attempts. Try again in 30s.");
                    return;
                }
            }
            status_->set_text(err.empty() ? "Wrong passcode" : err);
        }
    }

    int lock_key_ = -1;
    bool set_mode_ = false;
    VerifyFn on_verify_;
    SuccessFn on_success_;
    PasscodeDots *dots_ = nullptr;
    Label *status_ = nullptr;
    View *first_key_ = nullptr;
    std::array<PillButton *, 10> digit_btns_{};
    PillButton *backspace_btn_ = nullptr;
    std::string entered_;
};

}  // namespace

// ---- POPUP A ---------------------------------------------------------------------------------------
void confirm_delete_profile(Ui &ui, const std::string &profile_name, std::function<void(Ui &)> on_delete) {
    auto d = std::make_unique<GlassDialog>(
        "Delete profile",
        "This will permanently delete " + profile_name + " and its library, history and searches. Are you sure?");
    auto &cancel = d->add_outline_button("Cancel", {}, false);
    d->add_outline_button("Delete", std::move(on_delete), true);
    ui.show_dialog(std::move(d));
    ui.focus(&cancel);
}

// ---- POPUP B ---------------------------------------------------------------------------------------
void open_pin_popup_verify(Ui &ui, app::Services &s, int key_index, const std::string &profile_name,
                           std::function<void(Ui &)> on_unlocked) {
    auto d = std::make_unique<PinPopupDialog>(
        "Enter passcode for " + profile_name, key_index, false,
        [&s, key_index](const std::string &pin, std::string &err) -> bool {
            if (!s.profiles.check_pin(key_index, pin)) {
                err = "Wrong passcode";
                return false;
            }
            return true;
        },
        std::move(on_unlocked));
    View *fk = d->first_key();
    ui.show_dialog(std::move(d));
    if (fk) ui.focus(fk);
}

void open_pin_popup_set(Ui &ui, std::function<void(Ui &, const std::string &)> on_set,
                        std::function<void(Ui &)> on_cancel) {
    auto step1 = std::make_shared<std::string>();
    auto step2 = std::make_shared<std::string>();
    auto step1_done = std::make_shared<bool>(false);
    auto completed = std::make_shared<bool>(false);
    auto open_confirm = std::make_shared<std::function<void(Ui &)>>();

    *open_confirm = [step1, step2, completed, on_set, on_cancel](Ui &u) {
        auto d = std::make_unique<PinPopupDialog>(
            "Confirm 4 digit passcode", -1, true,
            [step1, step2](const std::string &pin, std::string &err) -> bool {
                if (pin != *step1) {
                    err = "Passcodes don't match";
                    return false;
                }
                *step2 = pin;
                return true;
            },
            [step2, completed, on_set](Ui &v) {
                *completed = true;
                if (on_set) on_set(v, *step2);
            });
        d->on_dismiss = [completed, on_cancel](Ui &v) {
            if (!*completed && on_cancel) on_cancel(v);
        };
        View *fk = d->first_key();
        u.show_dialog(std::move(d));
        if (fk) u.focus(fk);
    };

    auto d = std::make_unique<PinPopupDialog>(
        "Set 4 digit passcode", -1, true,
        [step1, step1_done](const std::string &pin, std::string &) -> bool {
            *step1 = pin;
            *step1_done = true;
            return true;
        },
        [open_confirm](Ui &u) {
            if (*open_confirm) (*open_confirm)(u);
        });
    d->on_dismiss = [step1_done, completed, on_cancel](Ui &v) {
        if (!*step1_done && !*completed && on_cancel) on_cancel(v);
    };
    View *fk = d->first_key();
    ui.show_dialog(std::move(d));
    if (fk) ui.focus(fk);
}

// ---- PAGE 2: ProfileEditScreen ---------------------------------------------------------------------
ProfileEditScreen::ProfileEditScreen(app::Services &s, int edit_key_index, std::function<void(Ui &)> on_saved)
    : Screen(edit_key_index >= 0 ? "Edit Profile" : "New Profile"), s_(s), edit_key_(edit_key_index),
      on_saved_(std::move(on_saved)) {
    name = "profile_edit";

    if (is_edit()) {
        if (const profiles::Profile *p = s_.profiles.find(edit_key_)) {
            orig_name_ = p->name;
            orig_avatar_type_ = p->avatar_type;
            orig_art_id_ = p->art_id;
            orig_initials_color_ = p->initials_color;
            orig_pin_enabled_ = p->locked();
            had_existing_pin_ = p->locked();
        }
    } else {
        orig_name_.clear();
        orig_avatar_type_ = profiles::AvatarType::Initials;
        orig_art_id_ = 1;
        orig_initials_color_ = 0;
        orig_pin_enabled_ = false;
        had_existing_pin_ = false;
    }
    avatar_type_ = orig_avatar_type_;
    art_id_ = orig_art_id_;
    initials_color_ = orig_initials_color_;
    pin_enabled_ = orig_pin_enabled_;
    if (avatar_type_ == profiles::AvatarType::Art && art_id_ > kVisibleIcons) {
        art_offset_ = std::min(art_id_ - kVisibleIcons, profiles::kArtCount - kVisibleIcons);
    }

    add<SharedBlurredBackdropView>();

    // Single-screen floating layout (no vertical scrolling at 1080p or 720p).
    auto &root = add<Column>(18.0f);
    root.set_width(Dim::fill()).set_height(Dim::fill());
    root.set_padding({theme::kSafeX, 46.0f, theme::kSafeX, 42.0f});
    root.set_align(Align::Stretch, Align::Start);

    // Top-left title (~44px bold)
    root.add<ShadowLabel>(is_edit() ? "Edit profile" : "Create profile", 44.0f);

    // Main split: left (~67% controls) + right (~33% Preview)
    auto &main_row = root.add<wnk::ui::Row>(48.0f);
    main_row.set_width(Dim::fill()).set_height(Dim::fill());
    main_row.set_align(Align::Stretch, Align::Start);

    // ---- LEFT COLUMN -------------------------------------------------------------------------------
    auto &left = main_row.add<Column>(12.0f);
    left.set_width(Dim::fixed(1020.0f));
    left.set_align(Align::Start, Align::Start);

    // 1. Name pill (CLEAR-HISTORY BUTTON frosted fill)
    left.add<ShadowLabel>("Name", 26.0f, theme::Color::hex(0xFFFFFFEB));
    auto &tf = left.add<PillFrostedTextField>("Name");
    tf.set_max_length(static_cast<int>(profiles::kMaxProfileName));
    tf.set_text(orig_name_);
    tf.name = "profile_edit.name";
    name_field_ = &tf;

    name_error_ = &left.add<Label>("");
    name_error_->set_color(theme::Color::hex(0xFFB4B4FF)).set_font_size(22.0f);

    // 2. Profile icon heading
    auto &pi_hdr = left.add<ShadowLabel>("Profile icon", 28.0f);
    pi_hdr.set_padding({0, 4, 0, 0});

    // 3. Art row (< + 8 icons + >)
    left.add<ShadowLabel>("Art:", 24.0f, theme::Color::hex(0xFFFFFFD8));
    auto &art_row = left.add<wnk::ui::Row>(kCircleGap);
    art_row.set_align(Align::Start, Align::Center);

    auto &ap = art_row.add<PlainArrowButton>("chevron-left", "Previous art icons", [this](Ui &) {
        if (art_offset_ > 0) {
            --art_offset_;
            refresh_art_scroll();
        }
    });
    ap.name = "profile_edit.art.prev";
    art_prev_btn_ = &ap;

    for (int id = 1; id <= profiles::kArtCount; ++id) {
        if (id <= kVisibleIcons) preload_profile_art(id);
        auto &c = art_row.add<AvatarOptionCircle>(
            profiles::AvatarType::Art, id, 0, "",
            [this, id](Ui &) {
                avatar_type_ = profiles::AvatarType::Art;
                art_id_ = id;
                refresh_avatar_selection();
                refresh_preview();
            },
            [this, id](Ui &) {
                const int idx = id - 1;
                if (idx < art_offset_) {
                    art_offset_ = idx;
                    refresh_art_scroll();
                } else if (idx >= art_offset_ + kVisibleIcons) {
                    art_offset_ = idx - kVisibleIcons + 1;
                    refresh_art_scroll();
                }
            });
        c.name = "profile_edit.art." + std::to_string(id);
        c.accessible_label = "Art " + std::to_string(id);
        art_circles_.push_back(&c);
    }

    auto &an = art_row.add<PlainArrowButton>("chevron-right", "More art icons", [this](Ui &) {
        if (art_offset_ + kVisibleIcons < profiles::kArtCount) {
            ++art_offset_;
            refresh_art_scroll();
        }
    });
    an.name = "profile_edit.art.next";
    art_next_btn_ = &an;

    // 4. Initials row (< + 8 icons + >, plain colour when Name is empty, no "?")
    left.add<ShadowLabel>("Initials:", 24.0f, theme::Color::hex(0xFFFFFFD8));
    auto &init_row = left.add<wnk::ui::Row>(kCircleGap);
    init_row.set_align(Align::Start, Align::Center);

    auto &ip = init_row.add<PlainArrowButton>("chevron-left", "Previous initials colours", [this](Ui &) {
        if (init_offset_ > 0) {
            --init_offset_;
            refresh_init_scroll();
        }
    });
    ip.name = "profile_edit.init.prev";
    init_prev_btn_ = &ip;

    const std::string trimmed_orig = profiles::trim_profile_name(orig_name_);
    const std::string cur_init = trimmed_orig.empty() ? std::string() : profiles::initials(trimmed_orig);
    last_typed_name_ = orig_name_;
    for (int col_idx = 0; col_idx < profiles::kAvatarColours; ++col_idx) {
        auto &c = init_row.add<AvatarOptionCircle>(
            profiles::AvatarType::Initials, 1, col_idx, cur_init,
            [this, col_idx](Ui &) {
                avatar_type_ = profiles::AvatarType::Initials;
                initials_color_ = col_idx;
                refresh_avatar_selection();
                refresh_preview();
            },
            [this, col_idx](Ui &) {
                if (col_idx < init_offset_) {
                    init_offset_ = col_idx;
                    refresh_init_scroll();
                } else if (col_idx >= init_offset_ + kVisibleIcons) {
                    init_offset_ = col_idx - kVisibleIcons + 1;
                    refresh_init_scroll();
                }
            });
        c.name = "profile_edit.initials." + std::to_string(col_idx);
        c.accessible_label = "Initials colour " + std::to_string(col_idx + 1);
        init_circles_.push_back(&c);
    }

    auto &in = init_row.add<PlainArrowButton>("chevron-right", "More initials colours", [this](Ui &) {
        if (init_offset_ + kVisibleIcons < profiles::kAvatarColours) {
            ++init_offset_;
            refresh_init_scroll();
        }
    });
    in.name = "profile_edit.init.next";
    init_next_btn_ = &in;

    // 5. Lock Account row (toggle aligned with the last icon column of rows above: ~932px)
    auto &lock_row = left.add<wnk::ui::Row>(0.0f);
    lock_row.set_width(Dim::fixed(kArrowW + kCircleGap + kVisibleIcons * (kCircleSize + 10.0f) +
                                  (kVisibleIcons - 1) * kCircleGap));
    lock_row.set_padding({0, 14, 0, 0});
    lock_row.set_align(Align::Stretch, Align::Center);

    auto &lock_lbl = lock_row.add<ShadowLabel>("Lock Account", 28.0f);
    lock_lbl.set_width(Dim::fill());

    auto &tog = lock_row.add<IosPinToggle>(pin_enabled_, [this](Ui &u, bool on) {
        if (on) {
            pin_enabled_ = true;
            refresh_pin_ui();
            open_pin_popup_set(
                u,
                [this](Ui &, const std::string &pin) {
                    pin_enabled_ = true;
                    new_pin_ = pin;
                    if (auto *t = dynamic_cast<IosPinToggle *>(pin_toggle_)) t->set_value(true);
                    refresh_pin_ui();
                    passcode_error_->set_text("");
                },
                [this](Ui &) {
                    // User cancelled/backed out of setting passcode -> revert toggle back to OFF.
                    pin_enabled_ = false;
                    new_pin_.clear();
                    if (auto *t = dynamic_cast<IosPinToggle *>(pin_toggle_)) t->set_value(false);
                    refresh_pin_ui();
                });
        } else {
            pin_enabled_ = false;
            new_pin_.clear();
            refresh_pin_ui();
        }
    });
    tog.name = "profile_edit.pin_toggle";
    tog.accessible_label = "Lock Account";
    pin_toggle_ = &tog;

    // Small "Reset PIN?" link below Lock Account (only when locked)
    auto &rp = left.add<ResetPinLink>([this](Ui &u) {
        open_pin_popup_set(u, [this](Ui &, const std::string &pin) {
            pin_enabled_ = true;
            new_pin_ = pin;
            refresh_pin_ui();
            passcode_error_->set_text("");
        });
    });
    rp.name = "profile_edit.reset_pin";
    reset_pin_link_ = &rp;

    passcode_error_ = &left.add<Label>("");
    passcode_error_->set_color(theme::Color::hex(0xFFB4B4FF)).set_font_size(22.0f);

    // ---- RIGHT COLUMN: Preview ---------------------------------------------------------------------
    auto &right = main_row.add<Column>(18.0f);
    right.set_width(Dim::fill());
    right.set_padding({0, 8, 0, 0});
    right.set_align(Align::Center, Align::Start);

    auto &prev_hdr = right.add<ShadowLabel>("Preview", 28.0f);
    prev_hdr.set_align(Align::Center, Align::Start);

    auto &pv = right.add<PreviewAvatarView>();
    pv.set_align(Align::Center, Align::Start);
    pv.set_padding({0, 18, 0, 0});
    preview_view_ = &pv;

    // ---- BOTTOM-RIGHT: Cancel & Create profile / Save ---------------------------------------------
    auto &actions = root.add<wnk::ui::Row>(20.0f);
    actions.set_width(Dim::fill());
    actions.set_justify(Align::End);

    cancel_btn_ = &actions.add<PillButton>("Cancel", "", PillButton::Style::Glass,
                                           [this](Ui &u) { cancel_and_close(u); }, 56.0f);
    cancel_btn_->set_frosted(true);
    cancel_btn_->set_glow_enabled(false);
    cancel_btn_->name = "profile_edit.cancel";

    save_btn_ = &actions.add<PillButton>(is_edit() ? "Save" : "Create profile", "", PillButton::Style::Glass,
                                         [this](Ui &u) { save_and_close(u); }, 56.0f);
    save_btn_->set_frosted(true);
    save_btn_->set_glow_enabled(false);
    save_btn_->name = "profile_edit.save";

    refresh_avatar_selection();
    refresh_art_scroll();
    refresh_init_scroll();
    refresh_pin_ui();
    refresh_preview();
}

ProfileEditScreen::~ProfileEditScreen() {
    const auto &cur = s_.profiles.current();
    release_profile_art_cache(cur.avatar_type == profiles::AvatarType::Art ? cur.art_id : -1);
}

void ProfileEditScreen::on_show(Ui &ui) {
    Screen::on_show(ui);
    if (name_field_) ui.focus(name_field_);
}

void ProfileEditScreen::on_hide(Ui &ui) {
    if (name_field_) ui.end_text_input(name_field_);
    Screen::on_hide(ui);
}

bool ProfileEditScreen::on_back(Ui &ui) {
    cancel_and_close(ui);
    return true;
}

void ProfileEditScreen::update(Ui &ui, float dt) {
    Screen::update(ui, dt);
    if (name_field_) {
        const std::string cur = name_field_->text();
        if (cur != last_typed_name_) {
            last_typed_name_ = cur;
            const std::string trimmed = profiles::trim_profile_name(cur);
            const std::string init = trimmed.empty() ? std::string() : profiles::initials(trimmed);
            for (auto *v : init_circles_) {
                if (auto *c = dynamic_cast<AvatarOptionCircle *>(v)) c->set_initials(init);
            }
            refresh_preview();
            if (!name_error_->text().empty()) name_error_->set_text("");
        }
    }
}

void ProfileEditScreen::refresh_avatar_selection() {
    for (int i = 0; i < static_cast<int>(art_circles_.size()); ++i) {
        if (auto *c = dynamic_cast<AvatarOptionCircle *>(art_circles_[i])) {
            c->set_selected(avatar_type_ == profiles::AvatarType::Art && art_id_ == i + 1);
        }
    }
    for (int i = 0; i < static_cast<int>(init_circles_.size()); ++i) {
        if (auto *c = dynamic_cast<AvatarOptionCircle *>(init_circles_[i])) {
            c->set_selected(avatar_type_ == profiles::AvatarType::Initials && initials_color_ == i);
        }
    }
}

void ProfileEditScreen::refresh_art_scroll() {
    art_offset_ = std::clamp(art_offset_, 0, std::max(0, profiles::kArtCount - kVisibleIcons));
    if (auto *p = dynamic_cast<PlainArrowButton *>(art_prev_btn_)) p->set_active(art_offset_ > 0);
    if (auto *n = dynamic_cast<PlainArrowButton *>(art_next_btn_)) {
        n->set_active(art_offset_ + kVisibleIcons < profiles::kArtCount);
    }
    for (int i = 0; i < static_cast<int>(art_circles_.size()); ++i) {
        const bool vis = (i >= art_offset_ && i < art_offset_ + kVisibleIcons);
        art_circles_[i]->set_visible(vis);
        if (vis) preload_profile_art(i + 1);
    }
}

void ProfileEditScreen::refresh_init_scroll() {
    init_offset_ = std::clamp(init_offset_, 0, std::max(0, profiles::kAvatarColours - kVisibleIcons));
    if (auto *p = dynamic_cast<PlainArrowButton *>(init_prev_btn_)) p->set_active(init_offset_ > 0);
    if (auto *n = dynamic_cast<PlainArrowButton *>(init_next_btn_)) {
        n->set_active(init_offset_ + kVisibleIcons < profiles::kAvatarColours);
    }
    for (int i = 0; i < static_cast<int>(init_circles_.size()); ++i) {
        const bool vis = (i >= init_offset_ && i < init_offset_ + kVisibleIcons);
        init_circles_[i]->set_visible(vis);
    }
}

void ProfileEditScreen::refresh_pin_ui() {
    const bool locked_now = pin_enabled_ && (had_existing_pin_ || !new_pin_.empty());
    if (reset_pin_link_) reset_pin_link_->set_visible(locked_now);
    if (!pin_enabled_ && passcode_error_) passcode_error_->set_text("");
}

void ProfileEditScreen::refresh_preview() {
    auto *pv = dynamic_cast<PreviewAvatarView *>(preview_view_);
    if (!pv) return;
    const std::string raw = name_field_ ? name_field_->text() : orig_name_;
    const std::string trimmed = profiles::trim_profile_name(raw);
    const std::string init = trimmed.empty() ? std::string() : profiles::initials(trimmed);
    pv->set_state(avatar_type_, art_id_, initials_color_, trimmed, init);
}

bool ProfileEditScreen::has_unsaved_changes() const {
    const std::string cur_name = name_field_ ? profiles::trim_profile_name(name_field_->text()) : orig_name_;
    return cur_name != orig_name_ || avatar_type_ != orig_avatar_type_ || art_id_ != orig_art_id_ ||
           initials_color_ != orig_initials_color_ || pin_enabled_ != orig_pin_enabled_ || !new_pin_.empty();
}

void ProfileEditScreen::cancel_and_close(Ui &ui) {
    if (!has_unsaved_changes()) {
        s_.router->nav().pop(ui);
        return;
    }
    auto d = std::make_unique<GlassDialog>("Discard changes?", "Your unsaved profile changes will be lost.");
    auto &keep = d->add_outline_button("Keep editing", {}, false);
    d->add_outline_button(
        "Discard", [this](Ui &u) { s_.router->nav().pop(u); }, true);
    ui.show_dialog(std::move(d));
    ui.focus(&keep);
}

void ProfileEditScreen::save_and_close(Ui &ui) {
    const std::string trimmed = name_field_ ? profiles::trim_profile_name(name_field_->text()) : "";
    if (trimmed.empty()) {
        name_error_->set_text("Enter a profile name.");
        if (name_field_) ui.focus(name_field_);
        return;
    }
    if (s_.profiles.name_taken(trimmed, edit_key_)) {
        name_error_->set_text("That profile name is already in use.");
        if (name_field_) ui.focus(name_field_);
        return;
    }
    if (pin_enabled_ && new_pin_.empty() && !had_existing_pin_) {
        passcode_error_->set_text("Set a 4 digit passcode.");
        if (pin_toggle_) ui.focus(pin_toggle_);
        return;
    }

    if (is_edit()) {
        s_.profiles.update_profile(edit_key_, trimmed, avatar_type_, art_id_, initials_color_);
        if (!pin_enabled_) {
            s_.profiles.set_pin(edit_key_, "");
        } else if (!new_pin_.empty()) {
            s_.profiles.set_pin(edit_key_, new_pin_);
        }
        WNK_LOGI(kCat, "profiles: updated %d", edit_key_);
    } else {
        auto &added = s_.profiles.add_configured(trimmed, avatar_type_, art_id_, initials_color_,
                                                 pin_enabled_ ? new_pin_ : std::string());
        WNK_LOGI(kCat, "profiles: created %d", added.key_index);
    }
    s_.settings->set(settings::kProfiles, s_.profiles.to_json());
    s_.profile_changed.emit();

    auto cb = on_saved_;
    s_.router->nav().pop(ui);
    if (cb) cb(ui);
}

}  // namespace csweb::ui
