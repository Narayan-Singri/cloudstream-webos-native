// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/widgets/ios_toggle.hpp"

#include "ui/theme/theme.hpp"
#include "wnk/log.hpp"

#include <algorithm>

namespace csweb::ui {

using namespace wnk::ui;

IosToggle::IosToggle(bool initial, std::function<void(Ui &, bool)> on_change)
    : on_(initial), pos_t_(initial ? 1.0f : 0.0f), on_change_(std::move(on_change)) {
    set_focusable(true);
    set_focus_ring(false);
}

void IosToggle::set_value(bool on) {
    on_ = on;
    WNK_LOGI("csweb", "ios_toggle: set_value=%d", on_ ? 1 : 0);
}

void IosToggle::toggle(Ui &ui) {
    on_ = !on_;
    WNK_LOGI("csweb", "ios_toggle: pressed -> on=%d", on_ ? 1 : 0);
    if (on_change_) on_change_(ui, on_);
}

wnk::Size IosToggle::measure_content(Ui &, wnk::Size) { return {76.0f, 48.0f}; }

bool IosToggle::on_action(Ui &ui, const wnk::input::ActionEvent &e) {
    if (e.action != wnk::input::Action::Confirm) return false;
    if (e.phase == wnk::input::Phase::Press) toggle(ui);
    return true;
}

void IosToggle::update(Ui &ui, float dt) {
    View::update(ui, dt);
    const float step = std::min(1.0f, dt / 0.25f);
    pos_t_ += ((on_ ? 1.0f : 0.0f) - pos_t_) * step;
    focus_t_ += ((show_focus_ring_ && ui.is_focused(this) ? 1.0f : 0.0f) - focus_t_) * step;
}

void IosToggle::draw(Ui &ui) {
    const wnk::Rect base{frame().x + 2.0f, frame().y + 2.0f, 72.0f, 44.0f};
    const float s = 1.0f + 0.05f * focus_t_;
    const float nw = base.w * s, nh = base.h * s;
    const wnk::Rect f{base.x + (base.w - nw) * 0.5f, base.y + (base.h - nh) * 0.5f, nw, nh};
    const float rad = f.h * 0.5f;
    auto &r = ui.renderer();

    // Track fades smoothly between #E5E5EA (229,229,234) and iOS green #34C759 (52,199,89).
    const float cr = (229.0f + (52.0f - 229.0f) * pos_t_) / 255.0f;
    const float cg = (229.0f + (199.0f - 229.0f) * pos_t_) / 255.0f;
    const float cb = (234.0f + (89.0f - 234.0f) * pos_t_) / 255.0f;

    if (show_focus_ring_ && ui.is_focused(this)) {
        r.stroke_rect({f.x - 4, f.y - 4, f.w + 8, f.h + 8}, ui.fade(theme::Color::hex(0xFFFFFFFF)), 2.5f, rad + 4);
    }
    r.fill_rect(f, ui.fade(theme::Color{cr, cg, cb, 1.0f}), rad);
    r.stroke_rect(f, ui.fade(theme::Color::hex(0x00000033)), 1.5f, rad);

    const float pad = 3.5f * s;
    const float ks = f.h - pad * 2.0f;
    const float kx = f.x + pad + (f.w - pad * 2.0f - ks) * pos_t_;
    r.fill_rect({kx - 1.0f, f.y + pad + 2.0f, ks + 2.0f, ks + 2.0f}, ui.fade(theme::Color::hex(0x00000048)),
                ks * 0.5f + 1.0f);
    r.fill_rect({kx, f.y + pad, ks, ks}, ui.fade(theme::Color::hex(0xFFFFFFFF)), ks * 0.5f);
}

}  // namespace csweb::ui
