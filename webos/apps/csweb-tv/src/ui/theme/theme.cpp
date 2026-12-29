// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/theme/theme.hpp"

namespace csweb::ui::theme {

Color avatar_colour(int index) {
    static const Color colours[] = {
        Color::hex(0x5B6CFFFF), Color::hex(0xE0567AFF), Color::hex(0x2FA88BFF), Color::hex(0xE39A2EFF),
        Color::hex(0x8E5BD6FF), Color::hex(0x3D8FD9FF), Color::hex(0xE06B4BFF), Color::hex(0x6E7687FF),
    };
    return colours[index >= 0 && index < 8 ? index : 0];
}

wnk::ui::Theme make_kit_theme() {
    wnk::ui::Theme t;
    t.background = kBackground;
    t.surface = Color::hex(0x161A22FF);
    t.raised = Color::hex(0x222734FF);
    t.raised_focused = Color::hex(0x3A4258FF);
    t.text = kText;
    t.text_muted = kTextMuted;
    t.text_disabled = Color::hex(0x5D6474FF);
    t.accent = kAccent;
    t.focus_ring = wnk::render::kTransparent;
    t.scrim = Color::hex(0x05060ACC);
    t.placeholder = kPlaceholder;
    t.radius = kRadius;
    t.ring_width = 0.0f;
    t.ring_gap = 0.0f;
    t.text_size = kBody;
    t.small_size = kCaption;
    t.title_size = kTitle;
    return t;
}

}  // namespace csweb::ui::theme
