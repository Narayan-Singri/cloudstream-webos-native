// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/widgets/morph_dropdown.hpp"

#include "ui/theme/home_tokens.hpp"
#include "ui/theme/search_tokens.hpp"

#include "wnk/log.hpp"

#include <algorithm>
#include <cmath>

namespace csweb::ui {

using namespace wnk::ui;

namespace {
float lerp_f(float a, float b, float t) { return a + (b - a) * t; }

wnk::Rect lerp_rect(const wnk::Rect &a, const wnk::Rect &b, float t) {
    return {lerp_f(a.x, b.x, t), lerp_f(a.y, b.y, t), lerp_f(a.w, b.w, t), lerp_f(a.h, b.h, t)};
}
}  // namespace

// ---- MorphDropdown::ScrollList ---------------------------------------------------------------------

MorphDropdown::ScrollList::ScrollList(float row_height, float pad_x, float pad_y)
    : row_height_(row_height), pad_x_(pad_x), pad_y_(pad_y) {}

void MorphDropdown::ScrollList::set_scroll_target(float y, bool immediate) {
    scroll_target_ = std::clamp(y, 0.0f, max_scroll());
    if (immediate) scroll_y_ = scroll_target_;
}

void MorphDropdown::ScrollList::ensure_index_visible(size_t idx, bool immediate) {
    const float top = static_cast<float>(idx) * row_height_;
    const float bot = top + row_height_;
    const float vh = viewport_h();
    float st = scroll_target_;
    if (top < st) st = top;
    else if (vh > 0.0f && bot > st + vh) st = bot - vh;
    set_scroll_target(st, immediate);
}

void MorphDropdown::ScrollList::layout_content(Ui &ui, const wnk::Rect &c) {
    float y = c.y + pad_y_;
    const float w = std::max(0.0f, c.w - pad_x_ * 2.0f);
    for (auto &child : children()) {
        child->layout(ui, {c.x + pad_x_, y, w, row_height_});
        y += row_height_;
    }
    if (pending_initial_idx_.has_value() && c.h > pad_y_ * 2.0f) {
        const size_t idx = *pending_initial_idx_;
        pending_initial_idx_.reset();
        ensure_index_visible(idx, true);
    } else {
        scroll_target_ = std::clamp(scroll_target_, 0.0f, max_scroll());
        scroll_y_ = std::clamp(scroll_y_, 0.0f, max_scroll());
    }
}

void MorphDropdown::ScrollList::on_descendant_focused(Ui &ui, View *child, View *) {
    // Pointer hover must never trigger scrollIntoView / snap-back; only keyboard/remote navigation does.
    if (ui.focus_source() == FocusSource::Pointer) return;
    const auto &ch = children();
    for (size_t i = 0; i < ch.size(); ++i) {
        if (ch[i].get() == child) {
            ensure_index_visible(i, false);
            break;
        }
    }
}

bool MorphDropdown::ScrollList::on_action(Ui &ui, const wnk::input::ActionEvent &e) {
    if (e.phase == wnk::input::Phase::Release) return false;
    if (e.action == wnk::input::Action::Left || e.action == wnk::input::Action::Right) {
        return true;
    }
    if (e.action == wnk::input::Action::Down || e.action == wnk::input::Action::Up) {
        const auto &ch = children();
        View *foc = ui.focused();
        for (size_t i = 0; i < ch.size(); ++i) {
            if (ch[i].get() == foc) {
                if (e.action == wnk::input::Action::Down) {
                    if (i + 1 < ch.size()) {
                        ui.focus(ch[i + 1].get());
                        ensure_index_visible(i + 1, false);
                    }
                    return true;
                }
                if (i > 0) {
                    ui.focus(ch[i - 1].get());
                    ensure_index_visible(i - 1, false);
                    return true;
                }
                return false;  // Up from first row exits ScrollList to TypeRow/header
            }
        }
    }
    return false;
}

bool MorphDropdown::ScrollList::on_wheel(Ui &, float notches) {
    set_scroll_target(scroll_target_ - notches * row_height_, true);
    return true;
}

void MorphDropdown::ScrollList::update(Ui &ui, float dt) {
    View::update(ui, dt);
    scroll_y_ += (scroll_target_ - scroll_y_) * std::min(1.0f, dt * 14.0f);
}

// ---- MorphDropdown::OptionRow ----------------------------------------------------------------------

MorphDropdown::OptionRow::OptionRow(std::string label, std::string icon_name, bool selected, ClickHandler on_click)
    : label_(std::move(label)), has_icon_(!icon_name.empty()), selected_(selected), on_click_(std::move(on_click)) {
    set_focusable(true);
    set_focus_ring(false);
    accessible_label = label_;
    chev_shadow_ = &add<IconView>(icon_url("chevron-right", true));
    chev_shadow_->set_opacity(0.0f);
    chev_shadow_->set_visible(false);
    chev_ = &add<IconView>(icon_url("chevron-right"));
    chev_->set_opacity(0.0f);
    chev_->set_visible(false);
    if (has_icon_) icon_ = &add<IconView>(icon_url(icon_name));
}

wnk::Size MorphDropdown::OptionRow::measure_content(Ui &, wnk::Size available) {
    return {available.w > 0.0f ? available.w : 360.0f, kRowHeight};
}

bool MorphDropdown::OptionRow::on_action(Ui &ui, const wnk::input::ActionEvent &e) {
    if (e.action == wnk::input::Action::Confirm && e.phase == wnk::input::Phase::Press && on_click_) {
        on_click_(ui);
        return true;
    }
    return false;
}

void MorphDropdown::OptionRow::layout_content(Ui &ui, const wnk::Rect &c) {
    const float csz = 16.0f;
    const float base_cx = pill_selected_ ? (c.x + 18.0f) : (c.x + 12.0f);
    const float cx = base_cx + 4.0f * hover_t_;
    const float cy = c.y + (c.h - csz) * 0.5f;
    chev_shadow_->layout(ui, {cx, cy + 1.5f, csz, csz});
    chev_->layout(ui, {cx, cy, csz, csz});
    if (!icon_) return;
    const float isz = 24.0f * (1.0f + 0.03f * hover_t_);
    icon_->layout(ui, {c.x + 14.0f + 20.0f * hover_t_, c.y + (c.h - isz) * 0.5f, isz, isz});
}

void MorphDropdown::OptionRow::update(Ui &ui, float dt) {
    View::update(ui, dt);
    const float target = ui.is_focused(this) ? 1.0f : 0.0f;
    const float prev = hover_t_;
    hover_t_ += (target - hover_t_) * std::min(1.0f, dt / 0.15f);
    const bool show_chev = hover_t_ > 0.01f;
    chev_->set_visible(show_chev);
    chev_shadow_->set_visible(show_chev);
    const bool is_split = (label_.find('\t') != std::string::npos);
    chev_->set_opacity(is_split ? 0.0f : hover_t_);
    chev_shadow_->set_opacity(is_split ? 0.0f : 0.45f * hover_t_);
    if (std::fabs(hover_t_ - prev) > 0.001f) layout_content(ui, frame());
}

void MorphDropdown::OptionRow::draw(Ui &ui) {
    auto &r = ui.renderer();
    const wnk::Rect f = frame();
    const bool is_split = (label_.find('\t') != std::string::npos);
    if (selected_ || (is_split && hover_t_ > 0.01f)) {
        const float a = selected_ ? 1.0f : hover_t_;
        if (pill_selected_ || is_split) {
            const wnk::Rect pr{f.x + 6.0f, f.y + 4.0f, std::max(0.0f, f.w - 12.0f), std::max(0.0f, f.h - 8.0f)};
            r.fill_rect(pr, ui.fade(theme::kSurfaceRaised.with_alpha(theme::kSurfaceRaised.a * a)), pr.h * 0.5f);
        } else {
            r.fill_rect(f, ui.fade(theme::kSurfaceRaised), 16.0f);
        }
    }
    const float scale = 1.0f + 0.03f * hover_t_;
    const float sz = theme::kLabel * scale;
    const float base_x = has_icon_ ? 52.0f : (pill_selected_ ? 24.0f : 18.0f);
    const float x = f.x + base_x + (is_split ? 0.0f : 20.0f * hover_t_);
    std::string left_lbl = label_;
    std::string right_lbl;
    if (is_split) {
        const size_t tab = label_.find('\t');
        left_lbl = label_.substr(0, tab);
        right_lbl = label_.substr(tab + 1);
    }
    const wnk::render::TextStyle fg{
        ui.theme().bold, sz, ui.fade(theme::kText.with_alpha(selected_ || hover_t_ > 0.1f ? 1.0f : 0.92f))};
    float right_w = 0.0f;
    if (!right_lbl.empty()) {
        right_w = r.measure_text(fg, right_lbl) + 16.0f;
    }
    const float room = std::max(0.0f, f.right() - 24.0f - right_w - x);
    std::string shown = left_lbl;
    if (r.measure_text(fg, shown) > room) {
        const auto lines = Label::wrap(r, fg, shown, room, 1);
        shown = lines.empty() ? std::string() : lines.front();
    }
    const float baseline = f.y + (f.h - r.line_height(fg)) * 0.5f + r.ascent(fg);
    if (!right_lbl.empty()) {
        const float rw = r.measure_text(fg, right_lbl);
        const wnk::render::TextStyle rfg{
            ui.theme().regular, sz * 0.92f, ui.fade(theme::kText.with_alpha(0.78f))};
        r.draw_text(rfg, {f.right() - 24.0f - rw, baseline}, right_lbl);
    }
    if (hover_t_ > 0.01f) {
        const wnk::render::TextStyle sh{ui.theme().bold, sz,
                                        ui.fade(theme::Color::hex(0x00000080).with_alpha(0.5f * hover_t_))};
        r.draw_text(sh, {x, baseline + 2.0f}, shown);
    }
    r.draw_text(fg, {x, baseline}, shown);
}

// ---- MorphDropdown::BackdropView & BodyView --------------------------------------------------------

class MorphDropdown::BackdropView : public View {
 public:
    explicit BackdropView(ClickHandler on_click) : on_click_(std::move(on_click)) {
        set_focusable(true);
        set_focus_ring(false);
    }

 protected:
    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (e.action == wnk::input::Action::Confirm && e.phase == wnk::input::Phase::Press && on_click_) {
            on_click_(ui);
            return true;
        }
        return false;
    }

 private:
    ClickHandler on_click_;
};

class MorphDropdown::BodyView : public View {
 protected:
    // MorphDropdown::layout_body() positions every child of body_; skip default View::layout_content
    // so ScrollList is never laid out at tgt before layout_body sets its clipped viewport rect.
    void layout_content(Ui &, const wnk::Rect &) override {}
};

// ---- MorphDropdown ---------------------------------------------------------------------------------

MorphDropdown::MorphDropdown(View &anchor, float corner_radius) : anchor_(&anchor), corner_radius_(corner_radius) {
    set_focus_scope(true, true);
    set_visible(false);
    backdrop_ = &add<BackdropView>([this](Ui &u) { close_morph(u); });
    body_ = &add<BodyView>();
}

void MorphDropdown::open_morph(Ui &) {
    target_open_ = true;
    settled_ = false;
    blur_fade_t_ = 0.0f;
    set_visible(true);
    body_->set_visible(true);
    body_->set_opacity(0.0f);
    invalidate();
    if (on_open_changed_) on_open_changed_(true);
}

void MorphDropdown::close_morph(Ui &ui) {
    if (!target_open_) return;
    target_open_ = false;
    settled_ = false;
    blur_fade_t_ = 0.0f;
    if (anchor_) ui.focus(anchor_);
    if (on_open_changed_) on_open_changed_(false);
}

bool MorphDropdown::on_action(Ui &ui, const wnk::input::ActionEvent &e) {
    if (e.action == wnk::input::Action::Back && e.phase == wnk::input::Phase::Press) {
        close_morph(ui);
        return true;
    }
    if (e.phase == wnk::input::Phase::Press && ui.focused() == backdrop_ &&
        (e.action == wnk::input::Action::Up || e.action == wnk::input::Action::Down ||
         e.action == wnk::input::Action::Left || e.action == wnk::input::Action::Right)) {
        ui.focus_within(body_);
        return true;
    }
    return false;
}

void MorphDropdown::layout_content(Ui &ui, const wnk::Rect &) {
    backdrop_->layout(ui, frame());
    const wnk::Rect tgt = compute_target_rect();
    body_->layout(ui, tgt);
    layout_body(ui, tgt);
}

void MorphDropdown::update(Ui &ui, float dt) {
    View::update(ui, dt);
    if (!visible()) return;
    if (target_open_) {
        anim_t_ = std::min(1.0f, anim_t_ + dt / home_tokens::kMorphOpenSec);
        if (anim_t_ >= 1.0f) {
            settled_ = true;
            blur_fade_t_ = std::min(1.0f, blur_fade_t_ + dt / home_tokens::kMorphBlurFadeSec);
        }
    } else {
        anim_t_ = std::max(0.0f, anim_t_ - dt / home_tokens::kMorphCloseSec);
        if (anim_t_ <= 0.0f) {
            set_visible(false);
            body_->set_visible(false);
            content_alpha_ = 0.0f;
            update_body(ui, dt, 0.0f);
            return;
        }
    }
    const float eased = search_tokens::ease_tab_transition(anim_t_);
    content_alpha_ = std::clamp((eased - 0.55f) / 0.45f, 0.0f, 1.0f);
    body_->set_visible(true);
    body_->set_opacity(content_alpha_);
    update_body(ui, dt, content_alpha_);
}

void MorphDropdown::draw(Ui &ui) {
    if (!visible()) return;
    const wnk::Rect a = anchor_ ? anchor_->screen_rect() : wnk::Rect{};
    const wnk::Rect b = compute_target_rect();
    const float eased = search_tokens::ease_tab_transition(anim_t_);
    const wnk::Rect r = lerp_rect(a, b, eased);
    const float rad = lerp_f(a.h * 0.5f, corner_radius_, eased);
    auto &ren = ui.renderer();
    if (!settled_ || !target_open_ || blur_fade_t_ < 0.99f) {
        ren.fill_rect(r, ui.fade(theme::kGlass), rad);
        ren.stroke_rect(r, ui.fade(theme::kGlassBorder), 1.0f, rad);
    }
    if (settled_ && target_open_ && blur_fade_t_ > 0.01f) {
        surface_.draw(ui, r, rad, glass::panel_style(), ui.alpha() * blur_fade_t_, {}, glass::scroll_shift(*this));
    }
}

}  // namespace csweb::ui
