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
inline constexpr float kHeroFadeEndP = 0.35f;         // p at which hero details & dots have faded out
inline constexpr float kHeroDetailsShiftY = 72.0f;    // upward shift of hero details as p goes 0 -> 1

// ---- Pre-blurred hero background & crossfade --------------------------------------------------------
inline constexpr int kHeroBlurMaxWidth = 240;         // low-res copy width for fast, smooth Gaussian blur
inline constexpr int kHeroBlurRadius = 7;             // box-blur radius (3 passes)
inline constexpr float kHeroBlurOverscan = 1.04f;     // slight scale-up to hide blurred edge clamping
inline constexpr bool HERO_DEBUG_FAST = false;        // set true for 8s auto-advance testing, false for 5 min
inline constexpr double HERO_AUTO_ADVANCE_MS = HERO_DEBUG_FAST ? 8000.0 : 300000.0;
inline constexpr double HERO_PRELOAD_LEAD_MS = HERO_DEBUG_FAST ? 3000.0 : 30000.0;  // preload next banner 30s before switch
inline constexpr double HERO_TRANSITION_MS = 700.0;        // 700ms Apple TV parallax hero transition
inline constexpr float kHeroBackdropCrossfadeSec = static_cast<float>(HERO_TRANSITION_MS / 1000.0);
inline constexpr double kHeroDecodeTimeoutMs = 3000.0;    // 3s safeguard fallback if image decode stalls
inline constexpr float kHeroInfoCrossfadeSec = 0.65f;     // info block out (400ms) + in (500ms, overlap)

// ---- Wheel & pointer edge navigation ----------------------------------------------------------------
inline constexpr double kWheelCooldownMs = 260.0;     // one wheel notch = one row step cooldown
inline constexpr float kRowEdgeZoneRatio = 0.09f;     // 9% left/right edge zone on horizontal tile rows
inline constexpr double kRowEdgeDwellMs = 250.0;      // dwell before first tile step
inline constexpr double kRowEdgeStepMs = 450.0;       // repeat interval per single-tile step
inline constexpr double kEdgeDwellMs = 350.0;         // hero edge dwell
inline constexpr double kEdgeLockMs = 1000.0;         // hero edge lock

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

// ---- Shared Blurred Backdrop Scrim Tokens (matches Home p=1 legibility) ----------------------------
inline constexpr float kSharedBlurBaseScrimAlpha = 0.14f;    // subtle uniform darkening over bright posters
inline constexpr float kSharedBlurLeftScrimAlpha = 0.32f;    // matches Home p=1 left ramp (0.58 * 0.55)
inline constexpr float kSharedBlurBottomScrimAlpha = 0.40f;  // matches Home p=1 bottom ramp (0.72 * 0.55)

// ---- Morph Dropdown & Home Source Window Tokens -----------------------------------------------------
inline constexpr float kSourceWindowLeftAnchor = 1180.0f;         // left edge near NavBar's "Settings" tab
inline constexpr float kSourceWindowMinWidth = 520.0f;            // minimum width at 1080p
inline constexpr float kSourceWindowFallbackHeightRatio = 0.52f;  // 52% of 1080p height when ">" unmeasured
inline constexpr float kSourceWindowRadius = 28.0f;               // squircle corner radius
inline constexpr float kMorphOpenSec = 0.32f;                     // 320ms FLIP expand
inline constexpr float kMorphCloseSec = 0.22f;                    // 220ms collapse
inline constexpr float kMorphBlurFadeSec = 0.15f;                 // 150ms staged backdrop-blur cross-fade

// ---- Colours ----------------------------------------------------------------------------------------
inline constexpr Color kWhite = Color::hex(0xFFFFFFFF);
inline constexpr Color kHeroMetaColor = Color::hex(0xFFFFFFB8);
inline constexpr Color kHeroPlotColor = Color::hex(0xFFFFFFB3);  // ~70% white
inline constexpr Color kDotActive = Color::hex(0xFFFFFFFF);
inline constexpr Color kDotInactive = Color::hex(0xFFFFFF55);

}  // namespace csweb::ui::home_tokens
