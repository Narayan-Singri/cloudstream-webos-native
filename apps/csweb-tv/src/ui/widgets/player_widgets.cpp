// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/widgets/player_widgets.hpp"

#include "ui/theme/player_tokens.hpp"
#include "ui/theme/theme.hpp"
#include "ui/widgets/pill_button.hpp"

#include "wnk/ui/ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace csweb::ui {

using namespace wnk::ui;

namespace {

constexpr float kPi = 3.14159265358979323846f;

// Composes a frosted circular-arrow (spiral) RGBA texture with soft highlight & edge.
// - forward=true (+10): CLOCKWISE arc ending at upper-right (-45 deg), arrowhead pointing CW toward right.
// - forward=false (-10): exact horizontal mirror -> COUNTER-CLOCKWISE arc ending at upper-left, pointing left.
// - rot_rad: positive rotates in the icon's own forward direction (CW for +, CCW for -).
std::vector<uint8_t> make_spiral_texture(int size, bool forward, bool hovered, float rot_rad = 0.0f) {
    std::vector<uint8_t> rgba(static_cast<size_t>(size) * size * 4, 0);
    const float cx = size * 0.5f;
    const float cy = size * 0.5f;
    const float R = size * 0.36f;
    const float stroke = std::max(2.2f, size * 0.068f);

    // Clockwise arc in [25 deg, 315 deg] (screen coords: 0=right, 90=down, 180=left, 270=top, 315=upper-right).
    const float start_deg = 25.0f;
    const float end_deg = 315.0f;
    const float tip_ang = end_deg * kPi / 180.0f;
    const float tip_x = cx + R * std::cos(tip_ang);
    const float tip_y = cy + R * std::sin(tip_ang);
    // Clockwise tangent at tip_ang: (-sin, cos) -> (+0.707, +0.707) at 315 deg (diagonally outward right).
    const float tx = -std::sin(tip_ang);
    const float ty = std::cos(tip_ang);
    const float nx = -ty;
    const float ny = tx;
    const float head_len = size * 0.15f;
    const float head_half = size * 0.105f;

    const float base_alpha = hovered ? 0.92f : 0.76f;
    const float edge_boost = hovered ? 0.24f : 0.18f;
    const float cos_r = std::cos(-rot_rad);
    const float sin_r = std::sin(-rot_rad);

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float mx = (forward ? x : (size - 1 - x)) + 0.5f;
            const float my = y + 0.5f;
            const float rdx = mx - cx;
            const float rdy = my - cy;
            const float dx = (rot_rad != 0.0f) ? (rdx * cos_r - rdy * sin_r) : rdx;
            const float dy = (rot_rad != 0.0f) ? (rdx * sin_r + rdy * cos_r) : rdy;
            const float px = cx + dx;
            const float py = cy + dy;
            const float dist_r = std::hypot(dx, dy);

            float ang = std::atan2(dy, dx) * 180.0f / kPi;
            if (ang < 0.0f) ang += 360.0f;

            float d_arc = 1e6f;
            if (ang >= start_deg && ang <= end_deg) {
                d_arc = std::fabs(dist_r - R) - stroke * 0.5f;
            } else {
                const float a0 = start_deg * kPi / 180.0f;
                const float a1 = end_deg * kPi / 180.0f;
                const float x0 = cx + R * std::cos(a0);
                const float y0 = cy + R * std::sin(a0);
                const float x1 = cx + R * std::cos(a1);
                const float y1 = cy + R * std::sin(a1);
                d_arc = std::min(std::hypot(px - x0, py - y0), std::hypot(px - x1, py - y1)) - stroke * 0.5f;
            }

            // Arrowhead triangle extending forward from tip_x, tip_y along (tx, ty)
            const float vx = px - (tip_x - tx * head_len * 0.35f);
            const float vy = py - (tip_y - ty * head_len * 0.35f);
            const float u = vx * tx + vy * ty;
            const float v = std::fabs(vx * nx + vy * ny);
            float d_head = 1e6f;
            if (u >= -1.0f && u <= head_len + 1.0f) {
                const float max_v = head_half * std::max(0.0f, 1.0f - u / head_len);
                const float d_side = (v - max_v) * 0.85f;
                const float d_base = -u;
                d_head = std::max(d_side, d_base);
            }

            const float d = std::min(d_arc, d_head);
            const float cov = std::clamp(0.75f - d, 0.0f, 1.0f);
            if (cov <= 0.0f) continue;

            const float rim = std::clamp(1.0f - std::max(0.0f, -d) / (stroke * 0.45f), 0.0f, 1.0f);
            const float top_hl = std::max(0.0f, 1.0f - my / static_cast<float>(size)) * 0.16f;
            const float luma = std::clamp(0.86f + rim * edge_boost + top_hl, 0.0f, 1.0f);
            const float a = std::clamp(base_alpha + rim * 0.18f, 0.0f, 1.0f) * cov;

            uint8_t *o = &rgba[(static_cast<size_t>(y) * size + x) * 4];
            const uint8_t c = static_cast<uint8_t>(std::lround(luma * 255.0f));
            o[0] = c;
            o[1] = c;
            o[2] = static_cast<uint8_t>(std::lround(std::min(1.0f, luma + 0.02f) * 255.0f));
            o[3] = static_cast<uint8_t>(std::lround(a * 255.0f));
        }
    }
    return rgba;
}

// Composes a frosted translucent white spinner arc (260 deg sweep with smooth alpha tail).
std::vector<uint8_t> make_spinner_texture(int size, float angle_rad) {
    std::vector<uint8_t> rgba(static_cast<size_t>(size) * size * 4, 0);
    const float cx = size * 0.5f;
    const float cy = size * 0.5f;
    const float R = size * 0.36f;
    const float stroke = std::max(3.0f, size * 0.075f);
    const float sweep = 260.0f * kPi / 180.0f;

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float dx = (x + 0.5f) - cx;
            const float dy = (y + 0.5f) - cy;
            const float dist_r = std::hypot(dx, dy);
            const float d_ring = std::fabs(dist_r - R) - stroke * 0.5f;
            if (d_ring > 1.5f) continue;

            float ang = std::atan2(dy, dx) - angle_rad;
            while (ang < 0.0f) ang += 2.0f * kPi;
            while (ang >= 2.0f * kPi) ang -= 2.0f * kPi;

            float d = d_ring;
            float tail = 0.0f;
            if (ang <= sweep) {
                tail = ang / sweep;  // 0 at tail, 1 at head
            } else {
                const float hx = cx + R * std::cos(angle_rad + sweep);
                const float hy = cy + R * std::sin(angle_rad + sweep);
                d = std::hypot((x + 0.5f) - hx, (y + 0.5f) - hy) - stroke * 0.5f;
                tail = 1.0f;
            }
            const float cov = std::clamp(0.75f - d, 0.0f, 1.0f);
            if (cov <= 0.0f) continue;

            const float rim = std::clamp(1.0f - std::max(0.0f, -d) / (stroke * 0.45f), 0.0f, 1.0f);
            const float a = cov * (0.20f + 0.72f * tail) * (0.85f + 0.15f * rim);
            uint8_t *o = &rgba[(static_cast<size_t>(y) * size + x) * 4];
            o[0] = 242;
            o[1] = 244;
            o[2] = 248;
            o[3] = static_cast<uint8_t>(std::lround(std::clamp(a, 0.0f, 1.0f) * 255.0f));
        }
    }
    return rgba;
}

std::vector<uint8_t> make_vertical_gradient(int h, bool top_down, float max_alpha) {
    std::vector<uint8_t> rgba(static_cast<size_t>(h) * 4, 0);
    for (int y = 0; y < h; ++y) {
        const float t = static_cast<float>(y) / static_cast<float>(std::max(1, h - 1));
        const float edge_t = top_down ? (1.0f - t) : t;
        // Smooth ease-out falloff from edge to transparent
        const float a = max_alpha * edge_t * edge_t;
        rgba[static_cast<size_t>(y) * 4 + 0] = 0;
        rgba[static_cast<size_t>(y) * 4 + 1] = 0;
        rgba[static_cast<size_t>(y) * 4 + 2] = 0;
        rgba[static_cast<size_t>(y) * 4 + 3] = static_cast<uint8_t>(std::lround(std::clamp(a, 0.0f, 1.0f) * 255.0f));
    }
    return rgba;
}

wnk::Rect scaled_rect(const wnk::Rect &r, float s) {
    const float nw = r.w * s;
    const float nh = r.h * s;
    return {r.x + (r.w - nw) * 0.5f, r.y + (r.h - nh) * 0.5f, nw, nh};
}

}  // namespace

std::string format_player_time(int64_t us, bool remaining) {
    if (us < 0) us = 0;
    const long long total_s = us / 1000000LL;
    const long long h = total_s / 3600;
    const long long m = (total_s / 60) % 60;
    const long long s = total_s % 60;
    char buf[32];
    if (h > 0) {
        std::snprintf(buf, sizeof buf, "%s%lld:%02lld:%02lld", remaining ? "-" : "", h, m, s);
    } else {
        std::snprintf(buf, sizeof buf, "%s%lld:%02lld", remaining ? "-" : "", m, s);
    }
    return buf;
}

// ====================================================================================================
// PlayerScrimOverlay
// ====================================================================================================

PlayerScrimOverlay::PlayerScrimOverlay() {
    set_focusable(false);
    set_width(Dim::fill());
    set_height(Dim::fill());
}

PlayerScrimOverlay::~PlayerScrimOverlay() {
    if (renderer_) {
        if (top_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(top_tex_);
        if (bot_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(bot_tex_);
    }
}

void PlayerScrimOverlay::draw(Ui &ui) {
    auto &r = ui.renderer();
    if (renderer_ != &r) {
        if (renderer_) {
            if (top_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(top_tex_);
            if (bot_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(bot_tex_);
        }
        renderer_ = &r;
        const auto top_px = make_vertical_gradient(128, true, 0.50f);
        const auto bot_px = make_vertical_gradient(128, false, 0.56f);
        top_tex_ = r.create_texture(1, 128, top_px.data());
        bot_tex_ = r.create_texture(1, 128, bot_px.data());
    }
    const wnk::Rect f = frame();
    const wnk::render::Color tint = ui.fade(player_tokens::kWhite);
    if (top_tex_ != wnk::render::kNoTexture) {
        r.draw_image(top_tex_, {f.x, f.y, f.w, f.h * 0.25f}, tint);
    }
    if (bot_tex_ != wnk::render::kNoTexture) {
        const float bh = f.h * 0.40f;
        r.draw_image(bot_tex_, {f.x, f.y + f.h - bh, f.w, bh}, tint);
    }
}

// ====================================================================================================
// FrostedSpinner
// ====================================================================================================

FrostedSpinner::FrostedSpinner(float size) : size_(size) {
    set_focusable(false);
    set_visible(false);
}

FrostedSpinner::~FrostedSpinner() {
    if (renderer_ && tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(tex_);
}

wnk::Size FrostedSpinner::measure_content(Ui &, wnk::Size) { return {size_, size_}; }

void FrostedSpinner::update(Ui &, float dt) {
    if (!visible()) return;
    angle_rad_ += 4.8f * dt;
    if (angle_rad_ >= 2.0f * kPi) angle_rad_ -= 2.0f * kPi;
}

void FrostedSpinner::draw(Ui &ui) {
    if (!visible()) return;
    auto &r = ui.renderer();
    const int px = static_cast<int>(std::lround(size_ * 1.5f));
    const auto rgba = make_spinner_texture(px, angle_rad_);
    if (renderer_ != &r || tex_ == wnk::render::kNoTexture || tex_size_ != px) {
        if (renderer_ && tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(tex_);
        renderer_ = &r;
        tex_size_ = px;
        tex_ = r.create_texture(px, px, rgba.data());
    } else if (!r.update_texture(tex_, px, px, rgba.data())) {
        r.destroy_texture(tex_);
        tex_ = r.create_texture(px, px, rgba.data());
    }
    if (tex_ != wnk::render::kNoTexture) {
        r.draw_image(tex_, frame(), ui.fade(player_tokens::kWhite));
    }
}

// ====================================================================================================
// PlayerIconButton
// ====================================================================================================

PlayerIconButton::PlayerIconButton(std::string icon, std::string label, Mode mode, ClickHandler on_click,
                                   float size, bool reveal_label)
    : Button("", std::move(on_click)),
      mode_(mode),
      label_text_(std::move(label)),
      size_(size),
      reveal_label_(reveal_label) {
    set_focus_ring(false);
    set_padding({});
    accessible_label = label_text_.empty() ? icon : label_text_;
    set_icon(std::move(icon));
}

PlayerIconButton &PlayerIconButton::set_icon(std::string icon) {
    if (icon == icon_ && (icon_.empty() || icon_light_)) return *this;
    icon_ = std::move(icon);
    if (icon_light_) remove_child(icon_light_);
    if (icon_dark_) remove_child(icon_dark_);
    icon_light_ = icon_dark_ = nullptr;
    shown_dark_ = false;
    if (!icon_.empty()) {
        icon_light_ = &add<IconView>(icon_url(icon_, false));
        icon_dark_ = &add<IconView>(icon_url(icon_, true));
        icon_dark_->set_visible(false);
    }
    invalidate();
    return *this;
}

PlayerIconButton &PlayerIconButton::set_label(std::string label) {
    label_text_ = std::move(label);
    accessible_label = label_text_.empty() ? icon_ : label_text_;
    return *this;
}

PlayerIconButton &PlayerIconButton::set_selected(bool on) {
    selected_ = on;
    return *this;
}

wnk::Size PlayerIconButton::measure_content(Ui &, wnk::Size) { return {size_, size_}; }

void PlayerIconButton::layout_content(Ui &ui, const wnk::Rect &content) {
    if (!icon_light_) return;
    const float icon_sz = size_ * (mode_ == Mode::Floating ? 0.56f : 0.46f);
    const wnk::Rect r{content.x + (content.w - icon_sz) * 0.5f, content.y + (content.h - icon_sz) * 0.5f, icon_sz, icon_sz};
    icon_light_->layout(ui, r);
    icon_dark_->layout(ui, r);
}

bool PlayerIconButton::on_action(Ui &ui, const wnk::input::ActionEvent &e) {
    if (e.action == wnk::input::Action::Confirm && e.phase == wnk::input::Phase::Press) {
        press_until_ms_ = ui.now_ms() + 140.0;
    }
    return Button::on_action(ui, e);
}

void PlayerIconButton::update(Ui &ui, float dt) {
    Button::update(ui, dt);
    const bool focused = ui.is_focused(this);
    const bool pressed = ui.now_ms() < press_until_ms_;
    focus_t_.target = focused ? 1.0f : 0.0f;
    focus_t_.step(dt);

    const float target_scale = pressed ? player_tokens::kPressScale
                                       : (focused ? player_tokens::kFocusScale : 1.0f);
    scale_.target = target_scale;
    scale_.step(dt);

    const bool dark = (mode_ == Mode::Frosted) && (focused || selected_);
    if (icon_light_ && dark != shown_dark_) {
        shown_dark_ = dark;
        icon_light_->set_visible(!dark);
        icon_dark_->set_visible(dark);
    }
}

void PlayerIconButton::draw(Ui &ui) {
    auto &r = ui.renderer();
    const wnk::Rect f = scaled_rect(frame(), scale_.value);
    const float radius = f.h * 0.5f;
    const bool focused = ui.is_focused(this);

    if (mode_ == Mode::Frosted) {
        if (focused || selected_) {
            r.fill_rect(f, ui.fade(player_tokens::kWhite), radius);
        } else {
            surface_.draw(ui, f, radius, player_tokens::panel_style(), ui.alpha(), {}, glass::scroll_shift(*this));
        }
    }
}

void PlayerIconButton::draw_over(Ui &ui) {
    if (!reveal_label_ || label_text_.empty() || focus_t_.value <= 0.02f) return;
    auto &r = ui.renderer();
    const wnk::Rect f = frame();
    const float a = std::clamp(focus_t_.value, 0.0f, 1.0f);
    const float y_off = (1.0f - a) * -6.0f;
    const wnk::render::TextStyle ts{ui.theme().bold, player_tokens::kLabelRevealSize,
                                    ui.fade(player_tokens::kWhite.with_alpha(a))};
    const float tw = r.measure_text(ts, label_text_);
    const float x = f.x + (f.w - tw) * 0.5f;
    const float baseline = f.y + f.h + 10.0f + y_off + r.ascent(ts);
    r.draw_text(ts, {x, baseline}, label_text_);
}

// ====================================================================================================
// SpiralSkipButton
// ====================================================================================================

SpiralSkipButton::SpiralSkipButton(bool forward, int seconds, ClickHandler on_click, float size)
    : Button("", std::move(on_click)), forward_(forward), seconds_(seconds), size_(size) {
    set_focus_ring(false);
    set_padding({});
    accessible_label = (forward ? "Forward " : "Rewind ") + std::to_string(seconds) + " seconds";
}

SpiralSkipButton::~SpiralSkipButton() {
    if (renderer_ && tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(tex_);
}

SpiralSkipButton &SpiralSkipButton::set_seconds(int seconds) {
    if (seconds_ != seconds) {
        seconds_ = seconds;
        accessible_label = (forward_ ? "Forward " : "Rewind ") + std::to_string(seconds_) + " seconds";
    }
    return *this;
}

wnk::Size SpiralSkipButton::measure_content(Ui &, wnk::Size) { return {size_, size_}; }

bool SpiralSkipButton::on_action(Ui &ui, const wnk::input::ActionEvent &e) {
    if (e.action == wnk::input::Action::Confirm && e.phase == wnk::input::Phase::Press) {
        press_until_ms_ = ui.now_ms() + 140.0;
    }
    return Button::on_action(ui, e);
}

void SpiralSkipButton::update(Ui &ui, float dt) {
    Button::update(ui, dt);
    const bool focused = ui.is_focused(this);
    const bool pressed = ui.now_ms() < press_until_ms_;
    focus_t_.target = focused ? 1.0f : 0.0f;
    focus_t_.step(dt);
    scale_.target = pressed ? player_tokens::kPressScale : (focused ? player_tokens::kFocusScale : 1.0f);
    scale_.step(dt);
}

void SpiralSkipButton::ensure_texture(wnk::render::Renderer &r) {
    const int px = static_cast<int>(std::lround(size_ * 2.0f));
    if (tex_ != wnk::render::kNoTexture && tex_size_ == px && renderer_ == &r) return;
    if (renderer_ && tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(tex_);
    renderer_ = &r;
    tex_size_ = px;
    const auto rgba = make_spiral_texture(px, forward_, false);
    tex_ = r.create_texture(px, px, rgba.data());
}

void SpiralSkipButton::draw(Ui &ui) {
    auto &r = ui.renderer();
    ensure_texture(r);
    const wnk::Rect f = scaled_rect(frame(), scale_.value);
    const float brightness = 0.85f + 0.15f * std::clamp(focus_t_.value, 0.0f, 1.0f);
    const wnk::render::Color tint = player_tokens::kWhite.with_alpha(brightness);
    if (tex_ != wnk::render::kNoTexture) {
        r.draw_image(tex_, f, ui.fade(tint));
    }
    const std::string num = std::to_string(seconds_);
    const float font_sz = size_ * 0.27f;
    const wnk::render::TextStyle ts{ui.theme().bold, font_sz,
                                    ui.fade(player_tokens::kFrostedGlyphHighlight.with_alpha(brightness))};
    const float tw = r.measure_text(ts, num);
    const float lh = r.line_height(ts);
    const float tx = f.x + (f.w - tw) * 0.5f;
    const float ty = f.y + (f.h - lh) * 0.5f + r.ascent(ts) + 1.0f;
    r.draw_text(ts, {tx, ty}, num);
}

// ====================================================================================================
// SeekFeedbackOverlay (single frosted spiral rotating once per press like a spring)
// ====================================================================================================

SeekFeedbackOverlay::SeekFeedbackOverlay() {
    set_focusable(false);
    set_width(Dim::fill());
    set_height(Dim::fill());
}

SeekFeedbackOverlay::~SeekFeedbackOverlay() {
    if (renderer_ && tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(tex_);
}

void SeekFeedbackOverlay::trigger(bool forward, int delta_seconds, double now_ms) {
    if (now_ms - last_trigger_ms_ > player_tokens::kSeekFeedbackMs || forward_ != forward) {
        total_seconds_ = 0;
    }
    forward_ = forward;
    total_seconds_ += delta_seconds;
    last_trigger_ms_ = now_ms;
    // One spring rotation in its own direction: start at -0.85 rad and settle smoothly to 0.
    spin_offset_.value = -0.95f;
    spin_offset_.target = 0.0f;
    alpha_.target = 1.0f;
}

void SeekFeedbackOverlay::clear() {
    total_seconds_ = 0;
    alpha_.target = 0.0f;
    alpha_.value = 0.0f;
    spin_offset_.value = 0.0f;
    spin_offset_.target = 0.0f;
}

void SeekFeedbackOverlay::update(Ui &ui, float dt) {
    if (alpha_.value <= 0.005f && alpha_.target <= 0.0f) return;
    if (ui.now_ms() - last_trigger_ms_ > player_tokens::kSeekFeedbackMs) {
        alpha_.target = 0.0f;
    }
    alpha_.step(dt);
    spin_offset_.step(dt);
}

void SeekFeedbackOverlay::draw(Ui &ui) {
    if (alpha_.value <= 0.01f) return;
    auto &r = ui.renderer();
    const float a = std::clamp(alpha_.value, 0.0f, 1.0f);
    const wnk::Rect f = frame();
    const float sz = 104.0f;
    const float cx = f.x + f.w * 0.5f + (forward_ ? 140.0f : -140.0f);
    const float cy = f.y + f.h * 0.5f;
    const wnk::Rect dst{cx - sz * 0.5f, cy - sz * 0.5f, sz, sz};

    const int px = 144;
    if (renderer_ != &r || tex_ == wnk::render::kNoTexture || tex_size_ != px ||
        last_drawn_fwd_ != forward_ || std::fabs(last_drawn_angle_ - spin_offset_.value) > 0.015f) {
        const auto rgba = make_spiral_texture(px, forward_, true, spin_offset_.value);
        if (renderer_ != &r || tex_ == wnk::render::kNoTexture || tex_size_ != px) {
            if (renderer_ && tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(tex_);
            renderer_ = &r;
            tex_size_ = px;
            tex_ = r.create_texture(px, px, rgba.data());
        } else if (!r.update_texture(tex_, px, px, rgba.data())) {
            r.destroy_texture(tex_);
            tex_ = r.create_texture(px, px, rgba.data());
        }
        last_drawn_fwd_ = forward_;
        last_drawn_angle_ = spin_offset_.value;
    }

    if (tex_ != wnk::render::kNoTexture) {
        r.draw_image(tex_, dst, player_tokens::kWhite.with_alpha(a));
    }

    const std::string label = std::to_string(total_seconds_);
    const wnk::render::TextStyle ts{ui.theme().bold, sz * 0.27f,
                                    player_tokens::kFrostedGlyphHighlight.with_alpha(a)};
    const float tw = r.measure_text(ts, label);
    const float lh = r.line_height(ts);
    r.draw_text(ts, {cx - tw * 0.5f, cy - lh * 0.5f + r.ascent(ts) + 1.0f}, label);
}

// ====================================================================================================
// CountdownPillButton
// ====================================================================================================

CountdownPillButton::CountdownPillButton(std::string label, double duration_sec, ClickHandler on_trigger)
    : Button("", std::move(on_trigger)), label_(std::move(label)), duration_sec_(duration_sec) {
    set_focus_ring(false);
    set_padding({});
    accessible_label = label_;
}

void CountdownPillButton::set_label(std::string label) {
    label_ = std::move(label);
    accessible_label = label_;
    invalidate();
}

void CountdownPillButton::start(double now_ms) {
    if (active_ || cancelled_) return;
    active_ = true;
    fired_ = false;
    progress_ = 0.0f;
    start_ms_ = now_ms;
}

void CountdownPillButton::cancel() {
    active_ = false;
    cancelled_ = true;
    progress_ = 0.0f;
}

wnk::Size CountdownPillButton::measure_content(Ui &ui, wnk::Size) {
    const wnk::render::TextStyle ts{ui.theme().bold, 24.0f, player_tokens::kWhite};
    const float tw = ui.renderer().measure_text(ts, label_ + "  8s");
    return {std::max(176.0f, tw + 56.0f), player_tokens::kSkipPillH};
}

void CountdownPillButton::update(Ui &ui, float dt) {
    Button::update(ui, dt);
    if (!active_ || cancelled_ || fired_) return;
    const double elapsed_s = (ui.now_ms() - start_ms_) / 1000.0;
    progress_ = std::clamp(static_cast<float>(elapsed_s / duration_sec_), 0.0f, 1.0f);
    if (progress_ >= 1.0f && !fired_) {
        fired_ = true;
        click(ui);
    }
    (void)dt;
}

void CountdownPillButton::draw(Ui &ui) {
    auto &r = ui.renderer();
    const wnk::Rect f = frame();
    const float radius = f.h * 0.5f;
    const bool focused = ui.is_focused(this);

    surface_.draw(ui, f, radius, player_tokens::panel_style(), ui.alpha(), {}, glass::scroll_shift(*this));
    if (focused) {
        r.stroke_rect(f, ui.fade(player_tokens::kWhite), 2.5f, radius);
    }

    const int rem = std::max(0, static_cast<int>(std::ceil(duration_sec_ * (1.0f - progress_))));
    const std::string text = active_ ? (label_ + "  " + std::to_string(rem) + "s") : label_;
    const wnk::render::TextStyle ts_white{ui.theme().bold, 24.0f, ui.fade(player_tokens::kWhite)};
    const wnk::render::TextStyle ts_black{ui.theme().bold, 24.0f, ui.fade(player_tokens::kBlack)};
    const float tw = r.measure_text(ts_white, text);
    const float lh = r.line_height(ts_white);
    const float tx = f.x + (f.w - tw) * 0.5f;
    const float ty = f.y + (f.h - lh) * 0.5f + r.ascent(ts_white);

    const float fill_w = f.w * progress_;
    if (fill_w > 1.0f) {
        r.push_clip({f.x, f.y, fill_w, f.h});
        r.fill_rect(f, ui.fade(player_tokens::kWhite), radius);
        r.draw_text(ts_black, {tx, ty}, text);
        r.pop_clip();
    }
    if (fill_w < f.w - 1.0f) {
        r.push_clip({f.x + fill_w, f.y, f.w - fill_w, f.h});
        r.draw_text(ts_white, {tx, ty}, text);
        r.pop_clip();
    }
}

// ====================================================================================================
// TimeToggleButton
// ====================================================================================================

TimeToggleButton::TimeToggleButton(std::function<void()> on_toggle)
    : Button("", [cb = std::move(on_toggle)](Ui &) {
          if (cb) cb();
      }) {
    set_focus_ring(false);
    set_padding({});
    accessible_label = "Toggle remaining time";
}

void TimeToggleButton::set_text(std::string text) {
    if (text_ != text) {
        text_ = std::move(text);
        invalidate();
    }
}

wnk::Size TimeToggleButton::measure_content(Ui &ui, wnk::Size) {
    const wnk::render::TextStyle ts{ui.theme().bold, player_tokens::kTimeTextSize, player_tokens::kWhite};
    const float w = ui.renderer().measure_text(ts, "-0:00:00");
    return {std::max(w + 18.0f, 88.0f), 38.0f};
}

void TimeToggleButton::draw(Ui &ui) {
    auto &r = ui.renderer();
    const wnk::Rect f = frame();
    const bool focused = ui.is_focused(this);
    if (focused) {
        r.fill_rect(f, ui.fade(player_tokens::kWhite), f.h * 0.5f);
    }
    const wnk::render::TextStyle ts{ui.theme().bold, player_tokens::kTimeTextSize,
                                    ui.fade(focused ? player_tokens::kBlack : player_tokens::kWhite)};
    const float tw = r.measure_text(ts, text_);
    const float lh = r.line_height(ts);
    r.draw_text(ts, {f.x + f.w - tw - 8.0f, f.y + (f.h - lh) * 0.5f + r.ascent(ts)}, text_);
}

// ====================================================================================================
// TimelinePill
// ====================================================================================================

TimelinePill::TimelinePill(SeekBar::SeekFn on_seek, SeekBar::ScrubFn on_scrub, std::function<void()> on_toggle_remaining) {
    set_width(Dim::fill());
    set_height(Dim::fixed(player_tokens::kTimelinePillH));
    set_focus_scope(false, true);

    left_time_ = &add<Label>("0:00");
    left_time_->set_font_size(player_tokens::kTimeTextSize).set_bold(true).set_color(player_tokens::kWhite);

    seek_bar_ = &add<SeekBar>(std::move(on_seek), std::move(on_scrub));
    seek_bar_->set_monochrome(true);
    seek_bar_->name = "player.seekbar";

    right_time_ = &add<TimeToggleButton>(std::move(on_toggle_remaining));
    right_time_->name = "player.timetoggle";
}

void TimelinePill::set_times(int64_t pos_us, int64_t dur_us, bool live, bool show_remaining) {
    seek_bar_->set_times(pos_us, dur_us);
    const int64_t shown = seek_bar_->shown_position();
    left_time_->set_text(format_player_time(shown));
    if (live) {
        right_time_->set_text("LIVE");
    } else if (dur_us > 0 && show_remaining) {
        const int64_t rem = std::max<int64_t>(0, dur_us - std::max<int64_t>(0, shown));
        right_time_->set_text(format_player_time(rem, true));
    } else if (dur_us > 0) {
        right_time_->set_text(format_player_time(dur_us));
    } else {
        right_time_->set_text("--:--");
    }
}

wnk::Size TimelinePill::measure_content(Ui &, wnk::Size available) {
    return {available.w, player_tokens::kTimelinePillH};
}

void TimelinePill::layout_content(Ui &ui, const wnk::Rect &content) {
    const float pad_x = 24.0f;
    const float gap = 20.0f;
    const wnk::Size ls = left_time_->measure(ui, {content.w, content.h});
    const wnk::Size rs = right_time_->measure(ui, {content.w, content.h});
    const float left_w = std::max(ls.w, 84.0f);
    const float right_w = rs.w;
    const float bar_w = std::max(60.0f, content.w - pad_x * 2.0f - left_w - right_w - gap * 2.0f);

    left_time_->layout(ui, {content.x + pad_x, content.y + (content.h - ls.h) * 0.5f, left_w, ls.h});
    const float bar_h = 28.0f;
    seek_bar_->layout(ui, {content.x + pad_x + left_w + gap, content.y + (content.h - bar_h) * 0.5f, bar_w, bar_h});
    right_time_->layout(ui, {content.x + content.w - pad_x - right_w, content.y + (content.h - rs.h) * 0.5f, right_w, rs.h});
}

void TimelinePill::draw(Ui &ui) {
    const wnk::Rect f = frame();
    surface_.draw(ui, f, f.h * 0.5f, player_tokens::panel_style(), ui.alpha(), {}, glass::scroll_shift(*this));
}

// ====================================================================================================
// EpisodeSidebar
// ====================================================================================================

EpisodeSidebar::EpisodeSidebar(SelectFn on_select, CloseFn on_close)
    : on_select_(std::move(on_select)), on_close_(std::move(on_close)) {
    set_width(Dim::fixed(player_tokens::kSidebarWidth));
    set_height(Dim::fill());
    set_focus_scope(true, true);
    set_visible(false);

    header_ = &add<Label>("Episodes", TextRole::Title);
    header_->set_bold(true).set_color(player_tokens::kWhite);

    arrow_up_ = &add<Label>("↑", TextRole::Small);
    arrow_up_->set_color(player_tokens::kWhiteMuted).set_align(Align::Center, Align::Center);

    scroll_ = &add<ScrollView>(Axis::Vertical);
    list_ = &scroll_->add<Column>(12);

    arrow_down_ = &add<Label>("↓", TextRole::Small);
    arrow_down_->set_color(player_tokens::kWhiteMuted).set_align(Align::Center, Align::Center);
}

void EpisodeSidebar::populate(const std::vector<library::EpisodeRef> &episodes, size_t current_index,
                              const std::function<int(const library::EpisodeRef &)> &progress_pct) {
    list_->clear_children();
    current_btn_ = nullptr;
    for (size_t i = 0; i < episodes.size(); ++i) {
        const auto &e = episodes[i];
        const int pct = progress_pct ? progress_pct(e) : 0;
        const std::string ep_prefix = e.episode > 0 ? ("Ep " + std::to_string(e.episode) + ": ") : "";
        auto &b = list_->add<PillButton>(ep_prefix + e.name, i == current_index ? "play" : "", PillButton::Style::Glass,
                                         [this, i](Ui &ui) {
                                             close();
                                             if (on_select_) on_select_(ui, i);
                                         },
                                         72);
        b.set_frosted(true);
        b.set_glow_enabled(false);
        b.set_selected(i == current_index);
        if (pct > 0) b.set_suffix("  ·  " + std::to_string(pct) + "%");
        b.name = "sidebar.ep." + std::to_string(i);
        if (i == current_index) current_btn_ = &b;
    }
    invalidate();
}

void EpisodeSidebar::open(Ui &ui) {
    open_ = true;
    slide_.target = 0.0f;
    set_visible(true);
    if (current_btn_) ui.focus(current_btn_);
    else ui.focus_within(this);
}

void EpisodeSidebar::close() {
    open_ = false;
    slide_.target = 1.0f;
}

wnk::Size EpisodeSidebar::measure_content(Ui &, wnk::Size available) {
    return {player_tokens::kSidebarWidth, available.h};
}

void EpisodeSidebar::layout_content(Ui &ui, const wnk::Rect &content) {
    const float pad = 28.0f;
    const wnk::Size hs = header_->measure(ui, {content.w, content.h});
    header_->layout(ui, {content.x + pad, content.y + pad, content.w - pad * 2.0f, hs.h});

    const wnk::Size us = arrow_up_->measure(ui, {content.w, content.h});
    const float up_y = content.y + pad + hs.h + 8.0f;
    arrow_up_->layout(ui, {content.x + pad, up_y, content.w - pad * 2.0f, us.h});

    const wnk::Size ds = arrow_down_->measure(ui, {content.w, content.h});
    const float down_y = content.y + content.h - pad - ds.h;
    arrow_down_->layout(ui, {content.x + pad, down_y, content.w - pad * 2.0f, ds.h});

    const float sy = up_y + us.h + 6.0f;
    const float sh = std::max(80.0f, down_y - 6.0f - sy);
    scroll_->layout(ui, {content.x + pad, sy, content.w - pad * 2.0f, sh});
}

void EpisodeSidebar::update(Ui &ui, float dt) {
    slide_.step(dt);
    set_translation({slide_.value * (player_tokens::kSidebarWidth + 48.0f), 0.0f});
    if (!open_ && slide_.value > 0.98f) {
        set_visible(false);
        return;
    }
    if (!open_) return;

    const float sy = scroll_->scroll_offset().y;
    const float max_s = scroll_->max_scroll();
    arrow_up_->set_opacity(sy > 4.0f ? 0.9f : 0.18f);
    arrow_down_->set_opacity(sy < max_s - 4.0f ? 0.9f : 0.18f);

    if (ui.pointer_active()) {
        const wnk::Rect sr = scroll_->screen_rect();
        const wnk::Point p = ui.pointer_position();
        if (p.x >= sr.x && p.x <= sr.x + sr.w && p.y >= sr.y && p.y <= sr.y + sr.h) {
            const float edge = 80.0f;
            if (p.y < sr.y + edge && sy > 0.0f) {
                const float speed = 420.0f * (1.0f - (p.y - sr.y) / edge);
                scroll_->scroll_to(sy - speed * dt, false);
            } else if (p.y > sr.y + sr.h - edge && sy < max_s) {
                const float speed = 420.0f * (1.0f - (sr.y + sr.h - p.y) / edge);
                scroll_->scroll_to(sy + speed * dt, false);
            }
        }
    }
}

bool EpisodeSidebar::on_action(Ui &ui, const wnk::input::ActionEvent &e) {
    if (open_ && e.action == wnk::input::Action::Back && e.phase != wnk::input::Phase::Release) {
        close();
        if (on_close_) on_close_(ui);
        return true;
    }
    return false;
}

void EpisodeSidebar::draw(Ui &ui) {
    const wnk::Rect f = frame();
    surface_.draw(ui, f, 28.0f, player_tokens::strong_panel_style(), ui.alpha(), translation());
}

}  // namespace csweb::ui
