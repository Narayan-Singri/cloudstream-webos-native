// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/widgets/pill_button.hpp"

#include "ui/theme/player_tokens.hpp"
#include "ui/theme/theme.hpp"
#include "ui/widgets/icons.hpp"

#include <algorithm>

namespace csweb::ui {

using namespace wnk::ui;

PillButton::PillButton(std::string text, std::string icon, Style style, ClickHandler on_click, float height)
    : Button(std::move(text), std::move(on_click)), style_(style), height_(height) {
    set_focus_ring(false);
    set_padding({});  // the pill's own insets are part of its measured size (Button pads otherwise)
    glow_.set_lift(0.0f);
    glow_.set_expand(0.0f);
    glow_.set_shadow_alpha(0.0f);
    set_icon(std::move(icon));
    if (this->text().empty() && accessible_label.empty()) accessible_label = icon_;
}

PillButton &PillButton::set_selected(bool on) {
    selected_ = on;
    const bool dark = style_ == Style::Primary || (selected_ && style_ == Style::Glass);
    if (icon_light_ && dark != shown_dark_) {
        shown_dark_ = dark;
        icon_light_->set_visible(!dark);
        icon_dark_->set_visible(dark);
    }
    return *this;
}

PillButton &PillButton::set_frosted(bool on) {
    frosted_ = on;
    return *this;
}

PillButton &PillButton::set_panel_frost(bool on) {
    frosted_ = on;
    panel_frost_ = on;
    return *this;
}

PillButton &PillButton::set_outline_style(bool on, bool strong) {
    outline_style_ = on;
    outline_strong_ = strong;
    if (on) glow_enabled_ = false;
    return *this;
}

bool PillButton::on_action(Ui &ui, const wnk::input::ActionEvent &e) {
    if (outline_style_ && e.action == wnk::input::Action::Confirm && e.phase == wnk::input::Phase::Press) {
        press_until_ms_ = ui.now_ms() + 130.0;
    }
    return Button::on_action(ui, e);
}

PillButton &PillButton::set_glow_enabled(bool on) {
    glow_enabled_ = on;
    if (!on) set_translation({});
    return *this;
}

PillButton &PillButton::set_suffix(std::string suffix) {
    suffix_ = std::move(suffix);
    invalidate();
    return *this;
}

PillButton &PillButton::set_icon(std::string icon) {
    if (icon == icon_ && (icon_.empty() || icon_light_)) return *this;  // callers may set it every frame
    icon_ = std::move(icon);
    if (icon_light_) remove_child(icon_light_);
    if (icon_dark_) remove_child(icon_dark_);
    icon_light_ = icon_dark_ = nullptr;
    shown_dark_ = false;  // new views start light: update() picks the variant again
    if (!icon_.empty()) {
        icon_light_ = &add<IconView>(icon_url(icon_));
        icon_dark_ = &add<IconView>(icon_url(icon_, true));
        icon_dark_->set_visible(false);
    }
    invalidate();
    return *this;
}

float PillButton::text_size() const { return height_ >= kDefaultHeight ? nav_metrics().text_size : theme::kCaption; }

wnk::Size PillButton::measure_content(Ui &ui, wnk::Size available) {
    const auto nm = nav_metrics();
    const float icon = icon_.empty() ? 0 : height_ * (nm.icon_size / nm.height);
    if (text().empty()) return {height_, height_};
    const wnk::render::TextStyle s{ui.theme().bold, text_size(), theme::kText};
    const float pad = height_ * (nm.h_pad / nm.height);
    const float gap = icon > 0 ? nm.icon_gap : 0;
    const float natural = pad * 2 + icon + gap + ui.renderer().measure_text(s, text() + suffix_);
    // No wider than the room given (a dialog's content width); draw() ends the text in an ellipsis.
    // A width under two heights is a measuring pass without room, not a limit.
    const bool limited = available.w >= height_ * 2 && natural > available.w;
    return {limited ? available.w : natural, height_};
}

void PillButton::layout_content(Ui &ui, const wnk::Rect &content) {
    if (icon_.empty()) return;
    const auto nm = nav_metrics();
    const float icon = height_ * (nm.icon_size / nm.height);
    float x;
    if (text().empty()) {
        x = content.x + (content.w - icon) * 0.5f;
    } else {
        x = content.x + height_ * (nm.h_pad / nm.height);
    }
    const wnk::Rect r{x, content.y + (content.h - icon) * 0.5f, icon, icon};
    icon_light_->layout(ui, r);
    icon_dark_->layout(ui, r);
}

void PillButton::update(Ui &ui, float dt) {
    Button::update(ui, dt);
    const bool focused = ui.is_focused(this);
    if (glow_enabled_) glow_.update(*this, dt, focused);
    if (outline_style_) {
        const bool pressed = ui.now_ms() < press_until_ms_;
        outline_focus_t_.target = focused ? 1.0f : 0.0f;
        outline_focus_t_.step(dt);
        outline_scale_.target = pressed ? 0.97f : (focused ? 1.04f : 1.0f);
        outline_scale_.step(dt);
    }
    const bool dark = focused || style_ == Style::Primary || (selected_ && style_ == Style::Glass);
    if (icon_light_ && dark != shown_dark_) {
        shown_dark_ = dark;
        icon_light_->set_visible(!dark);
        icon_dark_->set_visible(dark);
    }
}

void PillButton::draw(Ui &ui) {
    auto &r = ui.renderer();
    const bool focused = ui.is_focused(this);
    if (outline_style_) {
        const float s = outline_scale_.value;
        const wnk::Rect base = frame();
        const float nw = base.w * s, nh = base.h * s;
        const wnk::Rect f{base.x + (base.w - nw) * 0.5f, base.y + (base.h - nh) * 0.5f, nw, nh};
        const float radius = f.h * 0.5f;
        const float ft = outline_focus_t_.value;
        const float sh_a = (outline_strong_ ? 0.28f : 0.18f) + 0.12f * ft;
        r.fill_rect({f.x - 2, f.y + 3, f.w + 4, f.h + 4}, ui.fade(theme::Color::hex(0x000000FF).with_alpha(sh_a * 0.65f)),
                    radius + 2);
        r.fill_rect({f.x - 5, f.y + 6, f.w + 10, f.h + 10}, ui.fade(theme::Color::hex(0x000000FF).with_alpha(sh_a * 0.38f)),
                    radius + 5);
        if (focused || selected_) {
            r.fill_rect(f, ui.fade(theme::Color::hex(0xFFFFFFFF)), radius);
        } else {
            const float ow = outline_strong_ ? 2.5f : 1.5f;
            const auto oc = outline_strong_ ? theme::Color::hex(0xFFFFFFFF) : theme::Color::hex(0xFFFFFFD9);
            r.stroke_rect(f, ui.fade(oc), ow, radius);
        }
        if (text().empty()) return;
        const bool dark = focused || selected_;
        const wnk::render::TextStyle ts{ui.theme().bold, text_size(),
                                        ui.fade(dark ? theme::Color::hex(0x000000FF) : theme::Color::hex(0xFFFFFFFF))};
        const float icon = icon_.empty() ? 0 : height_ * 0.42f + 12;
        const float lh = r.line_height(ts);
        const float pad = height_ * 0.47f;
        const float suffix_w = suffix_.empty() ? 0 : r.measure_text(ts, suffix_);
        const float room = f.w - pad * 2 - icon - suffix_w;
        std::string shown = text();
        if (r.measure_text(ts, shown) > room + 0.5f) {
            const auto lines = Label::wrap(r, ts, shown, std::max(room, 0.0f), 1);
            shown = lines.empty() ? std::string() : lines.front();
        }
        const float baseline = f.y + (f.h - lh) * 0.5f + r.ascent(ts);
        const float x = f.x + pad + icon;
        const float advance = r.draw_text(ts, {x, baseline}, shown);
        if (!suffix_.empty()) r.draw_text(ts, {x + advance, baseline}, suffix_);
        return;
    }
    const wnk::Rect f = frame();
    const float radius = f.h * 0.5f;
    if (glow_enabled_) glow_.draw_under(ui, f, radius);
    if (style_ == Style::Primary) {
        if (focused && !glow_enabled_) {
            r.fill_rect({f.x - 6, f.y - 6, f.w + 12, f.h + 12}, ui.fade(theme::kFocusFill.with_alpha(0.3f)), radius + 6);
        }
        r.fill_rect(f, ui.fade(theme::kFocusFill), radius);
    } else if (focused || (selected_ && style_ == Style::Glass)) {
        r.fill_rect(f, ui.fade(theme::kFocusFill), radius);
    } else if (style_ == Style::Glass && frosted_) {
        const glass::Style gs = panel_frost_ ? glass::panel_style() : player_tokens::panel_style();
        surface_.draw(ui, f, radius, gs, 1, {}, glass::scroll_shift(*this));
    } else if (style_ == Style::Glass) {
        r.fill_rect(f, ui.fade(theme::kGlassBorder), radius);
        r.fill_rect({f.x + 1, f.y + 1, f.w - 2, f.h - 2}, ui.fade(theme::Color::hex(0x1E2129FF)), radius - 1);
    } else if (selected_) {
        r.fill_rect(f, ui.fade(theme::kSurfaceRaised), radius);
    }
    if (text().empty()) return;
    const bool dark = focused || style_ == Style::Primary || (selected_ && style_ == Style::Glass);
    const wnk::render::TextStyle s{ui.theme().bold, text_size(),
                                   ui.fade(!enabled() ? theme::kTextMuted : dark ? theme::kOnFocus : theme::kText)};
    const float icon = icon_.empty() ? 0 : height_ * 0.42f + 12;
    const float lh = r.line_height(s);
    const float pad = height_ * 0.47f;
    const float suffix_w = suffix_.empty() ? 0 : r.measure_text(s, suffix_);
    const float room = f.w - pad * 2 - icon - suffix_w;
    std::string shown = text();
    if (r.measure_text(s, shown) > room + 0.5f) {  // text that fits exactly is not cut by rounding
        const auto lines = Label::wrap(r, s, shown, std::max(room, 0.0f), 1);
        shown = lines.empty() ? std::string() : lines.front();
    }
    const float baseline = f.y + (f.h - lh) * 0.5f + r.ascent(s);
    const float x = f.x + pad + icon;
    const float advance = r.draw_text(s, {x, baseline}, shown);
    if (!suffix_.empty()) r.draw_text(s, {x + advance, baseline}, suffix_);
}

void PillButton::draw_over(Ui &ui) {
    if (glow_enabled_) glow_.draw_over(ui, frame(), frame().h * 0.5f);
}

}  // namespace csweb::ui
