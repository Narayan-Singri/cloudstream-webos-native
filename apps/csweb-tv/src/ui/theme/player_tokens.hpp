// SPDX-License-Identifier: GPL-3.0-or-later
//
// Player UI design tokens (1920x1080 logical canvas, scaled by the kit renderer for 720p/4K).
// Only three colour families are used anywhere in the player:
//   1. Frosted translucence with a very light greyish tint
//   2. Pure white
//   3. Pure black (for text/icons on a white focused or selected surface)
// Tune the frost/tint/alpha/timing constants here.
#pragma once

#include "ui/widgets/glass.hpp"
#include "wnk/render/color.hpp"

namespace csweb::ui::player_tokens {

using wnk::render::Color;

// ---- Colour tokens ----------------------------------------------------------------------------------
// Very light greyish frosted tint (stronger translucent frost + sheen over hardware video plane)
inline constexpr Color kGlassTint = Color::hex(0xD8DCE2FF);
inline constexpr float kGlassAlpha = 0.35f;        // frosted buttons & timeline pill over video
inline constexpr float kGlassAlphaStrong = 0.42f;  // stronger frost for episode sidebar
inline constexpr float kGlassAlphaDialog = 0.80f;  // modal popup panels over shared scrim
inline constexpr Color kGlassBg = kGlassTint.with_alpha(kGlassAlpha);
inline constexpr Color kGlassBgStrong = kGlassTint.with_alpha(kGlassAlphaStrong);
inline constexpr Color kGlassBorder = Color::hex(0xFFFFFF48);     // 1px hairline white border
inline constexpr Color kGlassHighlight = Color::hex(0xFFFFFF24);  // subtle top inner highlight
inline constexpr Color kSharedScrim = Color::hex(0x0A0C1068);     // single shared frost scrim for overlays

inline constexpr Color kWhite = Color::hex(0xFFFFFFFF);
inline constexpr Color kWhiteSoft = Color::hex(0xFFFFFFC8);
inline constexpr Color kWhiteMuted = Color::hex(0xFFFFFF88);
inline constexpr Color kBlack = Color::hex(0x000000FF);

// Frosted glyph tokens (no background container; used for +/-10s spiral icons)
inline constexpr Color kFrostedGlyphFill = kGlassTint.with_alpha(0.55f);
inline constexpr Color kFrostedGlyphEdge = Color::hex(0xFFFFFFCC);
inline constexpr Color kFrostedGlyphHighlight = Color::hex(0xFFFFFFF0);

// ---- Motion & timing tokens -------------------------------------------------------------------------
inline constexpr double kControlsHideMs = 5000.0;   // auto-hide after 5.0s of inactivity (playing or paused)
inline constexpr double kSeekFeedbackMs = 950.0;    // seek spiral animation fade-out after last press
inline constexpr double kAutoAdvanceSec = 8.0;      // Skip Intro / Next Episode fill-sweep countdown
inline constexpr int64_t kNextEpisodeLeadUs = 45000000LL;  // show Next Episode in final 45s of episode

inline constexpr float kAnimRate = 12.0f;           // ~250ms ease-out exponential smoothing
inline constexpr float kFocusScale = 1.08f;         // slight scale-up on hover/focus
inline constexpr float kPressScale = 0.94f;         // brief scale-down on press
inline constexpr float kControlsHideShiftY = 18.0f; // subtle translateY when controls fade out

// ---- Layout & typography tokens (1920x1080 logical px) ----------------------------------------------
inline constexpr float kSafeX = 96.0f;
inline constexpr float kSafeTop = 44.0f;
inline constexpr float kSafeBottom = 44.0f;

inline constexpr float kTopIconSize = 52.0f;
inline constexpr float kCenterPlaySize = 108.0f;
inline constexpr float kCenterSpiralSize = 84.0f;

inline constexpr float kTimelinePillH = 56.0f;
inline constexpr float kSkipPillH = 52.0f;
inline constexpr float kBottomBtnSize = 56.0f;
inline constexpr float kBottomSpiralSize = 52.0f;

inline constexpr float kSidebarWidth = 540.0f;
inline constexpr float kFrameStripCardW = 240.0f;
inline constexpr float kFrameStripCardH = 135.0f;

inline constexpr float kTitleSize = 44.0f;
inline constexpr float kSubtitleSize = 26.0f;
inline constexpr float kTimeTextSize = 24.0f;
inline constexpr float kLabelRevealSize = 20.0f;

// ---- Glass surface presets for the player -----------------------------------------------------------
inline glass::Style panel_style() {
    glass::Style s;
    s.tint = kGlassTint;
    s.tint_alpha = kGlassAlpha;
    s.ground_alpha = kGlassAlpha;
    s.border_top = 0.38f;
    s.border_bottom = 0.18f;
    s.highlight = 0.14f;
    s.shadow = true;
    return s;
}

inline glass::Style strong_panel_style() {
    glass::Style s = panel_style();
    s.tint_alpha = kGlassAlphaStrong;
    s.ground_alpha = kGlassAlphaStrong;
    s.border_top = 0.42f;
    s.border_bottom = 0.20f;
    s.highlight = 0.16f;
    s.resolution = 0.5f;
    return s;
}

inline glass::Style dialog_style() {
    glass::Style s = panel_style();
    s.tint = Color::hex(0x2A2D34FF);
    s.tint_alpha = 0.78f;
    s.ground_alpha = kGlassAlphaDialog;
    s.border_top = 0.36f;
    s.border_bottom = 0.16f;
    s.highlight = 0.12f;
    s.resolution = 0.25f;
    return s;
}

}  // namespace csweb::ui::player_tokens
