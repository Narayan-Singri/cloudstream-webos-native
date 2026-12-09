// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/profile_edit_screen.hpp"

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
constexpr float kPageSideMargin = 90.0f;
constexpr float kPageTopBottom = 52.0f;
constexpr float kSectionRadius = 28.0f;
constexpr float kCircleSize = 120.0f;
constexpr int kArtColumns = 6;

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
                                        ui.fade(theme::Color::hex(0x000000FF).with_alpha(0.55f))};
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

// Horizontal divider line: bold solid white or thin lighter white.
class DividerLine : public View {
 public:
    DividerLine(float thickness, wnk::render::Color color) : thickness_(thickness), color_(color) {}

 protected:
    wnk::Size measure_content(Ui &, wnk::Size available) override { return {available.w, std::max(4.0f, thickness_)}; }
    void draw(Ui &ui) override {
        const wnk::Rect f = frame();
        ui.renderer().fill_rect({f.x, f.y + (f.h - thickness_) * 0.5f, f.w, thickness_}, ui.fade(color_),
                                thickness_ * 0.5f);
    }

 private:
    float thickness_;
    wnk::render::Color color_;
};

// Sub-header row: "Art:" / "Initials:" followed on the same line by a 1px lighter white line.
class SubSectionHeader : public wnk::ui::Row {
 public:
    explicit SubSectionHeader(std::string title) : Row(18.0f) {
        set_width(Dim::fill());
        set_align(Align::Start, Align::Center);
        add<ShadowLabel>(std::move(title), 30.0f, theme::Color::hex(0xFFFFFFFF));
        auto &line = add<DividerLine>(1.5f, theme::Color::hex(0xFFFFFF60));
        line.set_width(Dim::fill());
    }
};

// White-bordered frosted fieldset-style section box with legend title on the top border.
class SectionBox : public wnk::ui::Column {
 public:
    explicit SectionBox(std::string legend, float gap = 20.0f) : Column(gap), legend_(std::move(legend)) {
        set_width(Dim::fill());
        set_padding({42.0f, 44.0f, 42.0f, 34.0f});
    }

 protected:
    void draw(Ui &ui) override {
        auto &r = ui.renderer();
        const wnk::Rect f = frame();
        const float top_inset = 20.0f;
        const wnk::Rect box{f.x, f.y + top_inset, f.w, std::max(40.0f, f.h - top_inset)};

        // Very subtle frosted interior so the blurred hero shows through cleanly.
        r.fill_rect(box, ui.fade(theme::Color::hex(0xFFFFFF0D)), kSectionRadius);

        const wnk::render::TextStyle ts{ui.theme().bold, 36.0f, ui.fade(theme::Color::hex(0xFFFFFFFF))};
        const wnk::render::TextStyle sh{ui.theme().bold, 36.0f,
                                        ui.fade(theme::Color::hex(0x000000FF).with_alpha(0.50f))};
        const float lw = r.measure_text(ts, legend_);
        const float lh = r.line_height(ts);
        const float lx = box.x + 44.0f;
        const float ly = box.y - lh * 0.5f + r.ascent(ts);
        const float gap_l = lx - 14.0f;
        const float gap_r = lx + lw + 14.0f;
        const auto border_col = ui.fade(theme::Color::hex(0xFFFFFFB3));  // rgba(255,255,255,0.70)

        // Draw 2px rounded border in 3 clipped bands so the top border stops cleanly around the legend.
        r.push_clip({box.x - 4, box.y - 4, std::max(0.0f, gap_l - (box.x - 4)), 28.0f});
        r.stroke_rect(box, border_col, 2.0f, kSectionRadius);
        r.pop_clip();

        r.push_clip({gap_r, box.y - 4, std::max(0.0f, box.right() + 4 - gap_r), 28.0f});
        r.stroke_rect(box, border_col, 2.0f, kSectionRadius);
        r.pop_clip();

        r.push_clip({box.x - 4, box.y + 8.0f, box.w + 8.0f, box.h + 8.0f});
        r.stroke_rect(box, border_col, 2.0f, kSectionRadius);
        r.pop_clip();

        r.draw_text(sh, {lx, ly + 2.0f}, legend_);
        r.draw_text(ts, {lx, ly}, legend_);
    }

 private:
    std::string legend_;
};

// Full-width pill-shaped Name input rendered with NAV GLASS (no dark box).
class PillGlassTextField : public GlowTextField {
 public:
    explicit PillGlassTextField(std::string placeholder) : GlowTextField(std::move(placeholder)) {
        set_chromeless(true);
        set_width(Dim::fill());
        set_height(Dim::fixed(68.0f));
        set_padding({32.0f, 16.0f, 32.0f, 16.0f});
    }

 protected:
    void update(Ui &ui, float dt) override {
        GlowTextField::update(ui, dt);
        const float target = ui.is_focused(this) ? 1.0f : 0.0f;
        focus_t_ += (target - focus_t_) * std::min(1.0f, dt / 0.18f);
    }

    void draw(Ui &ui) override {
        const wnk::Rect base = frame();
        const float s = 1.0f + 0.012f * focus_t_;
        const float nw = base.w * s, nh = base.h * s;
        const wnk::Rect f{base.x + (base.w - nw) * 0.5f, base.y + (base.h - nh) * 0.5f - 2.0f * focus_t_, nw, nh};
        const float rad = f.h * 0.5f;
        auto &r = ui.renderer();
        r.fill_rect({f.x - 3, f.y + 4, f.w + 6, f.h + 6},
                    ui.fade(theme::Color::hex(0x000000FF).with_alpha(0.16f + 0.16f * focus_t_)), rad + 3);
        surface_.draw(ui, f, rad, glass::panel_style(), ui.alpha(), {}, glass::scroll_shift(*this));
        if (ui.is_focused(this)) {
            r.stroke_rect(f, ui.fade(theme::Color::hex(0xFFFFFFFF)), 2.5f, rad);
        }
        GlowTextField::draw(ui);
    }

 private:
    float focus_t_ = 0.0f;
    glass::Surface surface_;
};

// Selectable 120px circular avatar item for Page 2 ("Art:" grid and "Initials:" row).
class AvatarOptionCircle : public View {
 public:
    AvatarOptionCircle(profiles::AvatarType type, int art_id, int initials_color, std::string initials, ClickHandler on_click)
        : type_(type), art_id_(art_id), initials_color_(initials_color), initials_(std::move(initials)),
          on_click_(std::move(on_click)) {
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
    wnk::Size measure_content(Ui &, wnk::Size) override { return {kCircleSize + 14.0f, kCircleSize + 14.0f}; }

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
        const float b = 30.0f;
        const float cx = c.x + c.w * 0.5f, cy = c.y + c.h * 0.5f;
        const float r_disc = kCircleSize * 0.5f;
        const float bx = cx + r_disc * 0.68f - b * 0.5f;
        const float by = cy + r_disc * 0.68f - b * 0.5f;
        check_icon_->layout(ui, {bx + 5, by + 5, b - 10, b - 10});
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
        const float sh_a = 0.22f + 0.24f * hover_t_;
        r.fill_rect({disc.x - 4, disc.y + 5, disc.w + 8, disc.h + 8},
                    ui.fade(theme::Color::hex(0x000000FF).with_alpha(sh_a)), rad + 4);
        draw_avatar_disc(ui, disc, type_, art_id_, initials_color_, initials_, kCircleSize * 0.38f * s);
        if (selected_ || focused) {
            r.stroke_rect({disc.x - 4, disc.y - 4, disc.w + 8, disc.h + 8}, ui.fade(theme::Color::hex(0xFFFFFFFF)),
                          4.0f, rad + 4);
        }
        if (selected_) {
            const float b = 30.0f;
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
    IconView *check_icon_ = nullptr;
    bool selected_ = false;
    float hover_t_ = 0.0f;
    float sel_t_ = 0.0f;
};

// True iOS-style switch (88x52px): OFF = #E9E9EA track + distinct white knob; ON = #34C759 green + white knob.
class IosPinToggle : public View {
 public:
    IosPinToggle(bool initial, std::function<void(Ui &, bool)> on_change)
        : on_(initial), pos_t_(initial ? 1.0f : 0.0f), on_change_(std::move(on_change)) {
        set_focusable(true);
        set_focus_ring(false);
    }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size) override { return {92.0f, 56.0f}; }

    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (e.action != wnk::input::Action::Confirm) return false;
        if (e.phase == wnk::input::Phase::Press) {
            on_ = !on_;
            if (on_change_) on_change_(ui, on_);
        }
        return true;
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        const float step = std::min(1.0f, dt / 0.24f);
        pos_t_ += ((on_ ? 1.0f : 0.0f) - pos_t_) * step;
        focus_t_ += ((ui.is_focused(this) ? 1.0f : 0.0f) - focus_t_) * step;
    }

    void draw(Ui &ui) override {
        const wnk::Rect base{frame().x + 2.0f, frame().y + 2.0f, 88.0f, 52.0f};
        const float s = 1.0f + 0.05f * focus_t_;
        const float nw = base.w * s, nh = base.h * s;
        const wnk::Rect f{base.x + (base.w - nw) * 0.5f, base.y + (base.h - nh) * 0.5f, nw, nh};
        const float rad = f.h * 0.5f;
        auto &r = ui.renderer();

        // Track fades smoothly between #E9E9EA (233,233,234) and iOS green #34C759 (52,199,89).
        const uint8_t tr = static_cast<uint8_t>(std::lround(233.0f + (52.0f - 233.0f) * pos_t_));
        const uint8_t tg = static_cast<uint8_t>(std::lround(233.0f + (199.0f - 233.0f) * pos_t_));
        const uint8_t tb = static_cast<uint8_t>(std::lround(234.0f + (89.0f - 234.0f) * pos_t_));

        if (ui.is_focused(this)) {
            r.stroke_rect({f.x - 4, f.y - 4, f.w + 8, f.h + 8}, ui.fade(theme::Color::hex(0xFFFFFFFF)), 3.0f, rad + 4);
        }
        r.fill_rect(f, ui.fade(theme::Color{tr, tg, tb, 255}), rad);
        // Subtle inner rim on OFF track so track and white knob always read distinctly.
        r.stroke_rect(f, ui.fade(theme::Color::hex(0x00000028)), 1.5f, rad);

        const float pad = 4.0f * s;
        const float ks = f.h - pad * 2.0f;
        const float kx = f.x + pad + (f.w - pad * 2.0f - ks) * pos_t_;
        // Soft drop shadow under white knob.
        r.fill_rect({kx - 1.0f, f.y + pad + 2.0f, ks + 2.0f, ks + 2.0f},
                    ui.fade(theme::Color::hex(0x00000044)), ks * 0.5f + 1.0f);
        r.fill_rect({kx, f.y + pad, ks, ks}, ui.fade(theme::Color::hex(0xFFFFFFFF)), ks * 0.5f);
    }

 private:
    bool on_;
    float pos_t_;
    float focus_t_ = 0.0f;
    std::function<void(Ui &, bool)> on_change_;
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

// Decode remote/keyboard digit (SDLK '0'..'9', SDL_SCANCODE 30..39, or numpad scancodes 89..98).
int digit_from_key_event(const wnk::input::KeyEvent &k) {
    if (k.keycode >= '0' && k.keycode <= '9') return k.keycode - '0';
    if (k.scancode >= 30 && k.scancode <= 38) return (k.scancode - 30) + 1;
    if (k.scancode == 39) return 0;
    if (k.scancode >= 89 && k.scancode <= 97) return (k.scancode - 89) + 1;
    if (k.scancode == 98) return 0;
    return -1;
}

// POPUP B dialog supporting direct remote 0-9 keys, Backspace/Delete/Clear, and SVG backspace icon.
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

void open_pin_popup_set(Ui &ui, std::function<void(Ui &, const std::string &)> on_set) {
    auto step1 = std::make_shared<std::string>();
    auto step2 = std::make_shared<std::string>();
    auto open_confirm = std::make_shared<std::function<void(Ui &)>>();

    *open_confirm = [step1, step2, on_set](Ui &u) {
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
            [step2, on_set](Ui &v) {
                if (on_set) on_set(v, *step2);
            });
        View *fk = d->first_key();
        u.show_dialog(std::move(d));
        if (fk) u.focus(fk);
    };

    auto d = std::make_unique<PinPopupDialog>(
        "Set 4 digit passcode", -1, true,
        [step1](const std::string &pin, std::string &) -> bool {
            *step1 = pin;
            return true;
        },
        [open_confirm](Ui &u) {
            if (*open_confirm) (*open_confirm)(u);
        });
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
    pin_expand_t_ = pin_enabled_ ? 1.0f : 0.0f;

    add<SharedBlurredBackdropView>();

    auto &scroll = add<ScrollView>();
    scroll.set_width(Dim::fill()).set_height(Dim::fill());

    auto &col = scroll.add<Column>(26.0f);
    col.set_width(Dim::fill());
    col.set_padding({kPageSideMargin, kPageTopBottom, kPageSideMargin, kPageTopBottom});
    col.set_align(Align::Start, Align::Start);

    // Page title (~52px bold)
    col.add<ShadowLabel>(is_edit() ? "Edit profile" : "Create profile", 52.0f);

    // ---- SECTION 1: "Name" -------------------------------------------------------------------------
    auto &name_box = col.add<SectionBox>("Name", 12.0f);
    auto &tf = name_box.add<PillGlassTextField>("Name");
    tf.set_max_length(static_cast<int>(profiles::kMaxProfileName));
    tf.set_text(orig_name_);
    tf.name = "profile_edit.name";
    name_field_ = &tf;

    name_error_ = &name_box.add<Label>("");
    name_error_->set_color(theme::Color::hex(0xFFB4B4FF)).set_font_size(26.0f);

    // ---- SECTION 2: "Profile Icon" -----------------------------------------------------------------
    auto &icon_box = col.add<SectionBox>("Profile Icon", 20.0f);
    icon_box.add<DividerLine>(3.5f, theme::Color::hex(0xFFFFFFFF));

    icon_box.add<SubSectionHeader>("Art:");
    auto &art_grid = icon_box.add<Grid>(kArtColumns, 24.0f);
    art_grid.set_width(Dim::fill());
    for (int id = 1; id <= profiles::kArtCount; ++id) {
        preload_profile_art(id);
        auto &c = art_grid.add<AvatarOptionCircle>(profiles::AvatarType::Art, id, 0, "", [this, id](Ui &) {
            avatar_type_ = profiles::AvatarType::Art;
            art_id_ = id;
            refresh_avatar_selection();
        });
        c.name = "profile_edit.art." + std::to_string(id);
        c.accessible_label = "Art " + std::to_string(id);
        art_circles_.push_back(&c);
    }

    icon_box.add<SubSectionHeader>("Initials:");
    auto &init_grid = icon_box.add<Grid>(profiles::kAvatarColours, 24.0f);
    init_grid.set_width(Dim::fill());
    const std::string cur_init = profiles::initials(orig_name_);
    last_typed_name_ = orig_name_;
    for (int col_idx = 0; col_idx < profiles::kAvatarColours; ++col_idx) {
        auto &c = init_grid.add<AvatarOptionCircle>(profiles::AvatarType::Initials, 1, col_idx, cur_init,
                                                    [this, col_idx](Ui &) {
                                                        avatar_type_ = profiles::AvatarType::Initials;
                                                        initials_color_ = col_idx;
                                                        refresh_avatar_selection();
                                                    });
        c.name = "profile_edit.initials." + std::to_string(col_idx);
        c.accessible_label = "Initials colour " + std::to_string(col_idx + 1);
        init_circles_.push_back(&c);
    }

    // ---- SECTION 3: "Privacy & Security" -----------------------------------------------------------
    auto &sec_box = col.add<SectionBox>("Privacy & Security", 18.0f);
    auto &pin_row = sec_box.add<wnk::ui::Row>(24.0f);
    pin_row.set_width(Dim::fill());
    pin_row.set_align(Align::Stretch, Align::Center);

    auto &pin_text_col = pin_row.add<Column>(6.0f);
    pin_text_col.set_width(Dim::fill());
    pin_text_col.add<ShadowLabel>("PIN protection", 32.0f);
    auto &pin_sub = pin_text_col.add<Label>("Require a 4 digit PIN to open this profile.");
    pin_sub.set_color(theme::Color::hex(0xFFFFFFBF)).set_font_size(26.0f);

    auto &tog = pin_row.add<IosPinToggle>(pin_enabled_, [this](Ui &u, bool on) {
        pin_enabled_ = on;
        if (!on) new_pin_.clear();
        refresh_pin_ui();
        if (on && passcode_btn_) u.focus(passcode_btn_);
    });
    tog.name = "profile_edit.pin_toggle";
    tog.accessible_label = "PIN protection";
    pin_toggle_ = &tog;

    passcode_box_ = &sec_box.add<Column>(10.0f);
    passcode_box_->set_width(Dim::fill());
    passcode_box_->set_opacity(pin_expand_t_);
    passcode_box_->set_visible(pin_enabled_);

    auto &pc_row = passcode_box_->add<wnk::ui::Row>(20.0f);
    pc_row.set_align(Align::Start, Align::Center);
    passcode_btn_ = &pc_row.add<PillButton>(
        had_existing_pin_ ? "Change passcode" : "Set 4 digit passcode", "lock", PillButton::Style::Glass,
        [this](Ui &u) {
            open_pin_popup_set(u, [this](Ui &, const std::string &pin) {
                new_pin_ = pin;
                refresh_pin_ui();
                passcode_error_->set_text("");
            });
        },
        64.0f);
    passcode_btn_->set_panel_frost(true);
    passcode_btn_->set_glow_enabled(false);
    passcode_btn_->name = "profile_edit.set_passcode";

    passcode_status_ = &pc_row.add<Label>("");
    passcode_status_->set_color(theme::Color::hex(0xFFFFFFFF)).set_font_size(28.0f);

    passcode_error_ = &passcode_box_->add<Label>("");
    passcode_error_->set_color(theme::Color::hex(0xFFB4B4FF)).set_font_size(26.0f);

    // ---- Bottom-right Cancel & Create profile / Save buttons ---------------------------------------
    auto &actions = col.add<wnk::ui::Row>(24.0f);
    actions.set_width(Dim::fill());
    actions.set_justify(Align::End);
    actions.set_padding({0, 12, 0, 0});

    cancel_btn_ = &actions.add<PillButton>("Cancel", "", PillButton::Style::Glass,
                                           [this](Ui &u) { cancel_and_close(u); }, 64.0f);
    cancel_btn_->set_frosted(true);
    cancel_btn_->set_glow_enabled(false);
    cancel_btn_->name = "profile_edit.cancel";

    save_btn_ = &actions.add<PillButton>(is_edit() ? "Save" : "Create profile", "", PillButton::Style::Glass,
                                         [this](Ui &u) { save_and_close(u); }, 64.0f);
    save_btn_->set_frosted(true);
    save_btn_->set_glow_enabled(false);
    save_btn_->name = "profile_edit.save";

    refresh_avatar_selection();
    refresh_pin_ui();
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
            const std::string init = profiles::initials(profiles::trim_profile_name(cur));
            for (auto *v : init_circles_) {
                if (auto *c = dynamic_cast<AvatarOptionCircle *>(v)) c->set_initials(init);
            }
            if (!name_error_->text().empty()) name_error_->set_text("");
        }
    }
    if (passcode_box_) {
        const float target = pin_enabled_ ? 1.0f : 0.0f;
        if (std::fabs(pin_expand_t_ - target) > 0.002f) {
            pin_expand_t_ += (target - pin_expand_t_) * std::min(1.0f, dt / 0.18f);
            passcode_box_->set_opacity(pin_expand_t_);
            if (!pin_enabled_ && pin_expand_t_ < 0.02f) passcode_box_->set_visible(false);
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

void ProfileEditScreen::refresh_pin_ui() {
    if (passcode_box_ && pin_enabled_) passcode_box_->set_visible(true);
    if (!pin_enabled_ && passcode_error_) passcode_error_->set_text("");
    if (passcode_btn_) {
        passcode_btn_->set_text((had_existing_pin_ || !new_pin_.empty()) ? "Change passcode" : "Set 4 digit passcode");
    }
    if (passcode_status_) {
        const bool has_pin = !new_pin_.empty() || (had_existing_pin_ && pin_enabled_);
        passcode_status_->set_text(has_pin ? "✓ Passcode set" : "");
    }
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
        if (passcode_btn_) ui.focus(passcode_btn_);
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
