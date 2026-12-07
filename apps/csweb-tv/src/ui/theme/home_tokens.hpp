// SPDX-License-Identifier: GPL-3.0-or-later
//
// Home screen design tokens (1920x1080 logical canvas, scaled by the kit renderer for 720p/4K).
// Tune hero height/peek, scroll-to-blur thresholds, blur parameters, and carousel timings here.
#pragma once

#include "ui/theme/theme.hpp"
#include "ui/widgets/glass.hpp"
#include "wnk/render/color.hpp"

namespace csweb::ui::home_tokens {

using wnk::render::Color;

// ---- Shared tile & focus tokens ---------------------------------------------------------------------
inline constexpr float kTileRadius = theme::kTileRadius;  // 16px at 1080p
inline constexpr float kTileFocusScale = 1.065f;
inline constexpr float kTileFocusBorderW = 2.5f;

// ---- Hero & scroll-driven transition (p: 0 -> 1) ----------------------------------------------------
inline constexpr float kHeroTopSpacer = 780.0f;       // where the first row peeks into the bottom of 1080p
inline constexpr float kScrollBlurDistance = 440.0f;  // scroll Y (px) at which p reaches 1.0 (fully frosted)
inline constexpr float kHeroFadeEndP = 0.72f;         // p at which hero details have faded out completely
inline constexpr float kHeroDetailsShiftY = 72.0f;    // upward shift of hero details as p goes 0 -> 1

// ---- Pre-blurred hero background & crossfade --------------------------------------------------------
inline constexpr int kHeroBlurMaxWidth = 240;         // low-res copy width for fast, smooth Gaussian blur
inline constexpr int kHeroBlurRadius = 7;             // box-blur radius (3 passes)
inline constexpr float kHeroBlurOverscan = 1.04f;     // slight scale-up to hide blurred edge clamping
inline constexpr double HERO_AUTO_ADVANCE_MS = 300000.0;  // 5 minutes auto-advance interval
inline constexpr float kHeroBackdropCrossfadeSec = 0.90f; // 800-1000ms Apple TV backdrop cross-dissolve
inline constexpr float kHeroInfoCrossfadeSec = 0.36f;     // ~350ms info block cross-fade

// ---- Pointer edge navigation ------------------------------------------------------------------------
inline constexpr float kEdgeZoneRatio = 0.09f;        // 9% left/right edge zone width
inline constexpr double kEdgeDwellMs = 350.0;         // pointer dwell time before triggering
inline constexpr double kEdgeLockMs = 1000.0;         // cooldown lock after a trigger

// ---- Double-blur band under NavBar ------------------------------------------------------------------
inline constexpr float kHeaderBlurBandH = 168.0f;

inline glass::Style header_blur_light() {
    glass::Style s = glass::panel_style();
    s.tint = Color::hex(0x10131AFF);
    s.tint_alpha = 0.26f;
    s.ground_alpha = 0.22f;
    s.border_top = 0.0f;
    s.border_bottom = 0.0f;
    s.highlight = 0.0f;
    s.shadow = false;
    s.fade_bottom = 0.75f;
    s.resolution = 0.25f;
    return s;
}

inline glass::Style header_blur_strong() {
    glass::Style s = header_blur_light();
    s.tint_alpha = 0.42f;
    s.ground_alpha = 0.36f;
    s.fade_bottom = 0.55f;
    return s;
}

// ---- Colours ----------------------------------------------------------------------------------------
inline constexpr Color kWhite = Color::hex(0xFFFFFFFF);
inline constexpr Color kHeroMetaColor = Color::hex(0xFFFFFFB8);
inline constexpr Color kHeroPlotColor = Color::hex(0xFFFFFFB3);  // ~70% white
inline constexpr Color kDotActive = Color::hex(0xFFFFFFFF);
inline constexpr Color kDotInactive = Color::hex(0xFFFFFF55);

}  // namespace csweb::ui::home_tokens
