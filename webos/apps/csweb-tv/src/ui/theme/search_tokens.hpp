// SPDX-License-Identifier: GPL-3.0-or-later
//
// Design tokens for the Search Page (layout/sizing/shimmer) and the State-Aware Nav Page
// Transition (duration, slide distance, cubic-bezier easing). Glass appearance reuses the
// shared NavBar recipe (glass::panel_style(), theme::kSurfaceRaised, theme::kFocusFill).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace csweb::ui::search_tokens {

// ---- Search Layout & Timing Tokens -----------------------------------------------------------------
inline constexpr float kSearchPanelRadius = 40.0f;
inline constexpr float kSearchBarHeight = 76.0f;
inline constexpr float kSearchPillInset = 5.0f;
inline constexpr float kSearchInnerPillHeight = kSearchBarHeight - 2.0f * kSearchPillInset;
inline constexpr float kSearchPanelMaxHeight = 776.0f;  // 1080 - top(146) - bar(76) - gap(34) - safe(48)
inline constexpr size_t kSearchMaxQueryChars = 80;
inline constexpr double kSuggestShimmerDelayMs = 300.0;

// ---- State-Aware Nav Page Transition Tokens --------------------------------------------------------
inline constexpr double kTabTransitionMs = 380.0;
inline constexpr double kTabTransitionReducedMs = 150.0;
inline constexpr float kTabSlideDistance = 1920.0f * 0.60f;  // 60% of 1080p logical canvas width

// Cubic-bezier(0.22, 1.0, 0.36, 1.0) approximation via Newton-Raphson for smooth macOS feel.
inline float ease_tab_transition(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    if (x <= 0.0f || x >= 1.0f) return x;
    constexpr float x1 = 0.22f, y1 = 1.0f, x2 = 0.36f, y2 = 1.0f;
    auto sample_x = [](float t) {
        const float u = 1.0f - t;
        return 3.0f * u * u * t * x1 + 3.0f * u * t * t * x2 + t * t * t;
    };
    auto sample_dx = [](float t) {
        const float u = 1.0f - t;
        return 3.0f * u * u * x1 + 6.0f * u * t * (x2 - x1) + 3.0f * t * t * (1.0f - x2);
    };
    float t = x;
    for (int i = 0; i < 6; ++i) {
        const float err = sample_x(t) - x;
        const float dx = sample_dx(t);
        if (std::fabs(err) < 1e-4f || std::fabs(dx) < 1e-5f) break;
        t = std::clamp(t - err / dx, 0.0f, 1.0f);
    }
    const float u = 1.0f - t;
    return 3.0f * u * u * t * y1 + 3.0f * u * t * t * y2 + t * t * t;
}

}  // namespace csweb::ui::search_tokens
