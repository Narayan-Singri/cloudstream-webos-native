// SPDX-License-Identifier: GPL-3.0-or-later
//
// Multi-color focus glow and depth elevation: extracts a 4-corner palette from poster artwork
// (or uses a theme-harmonious default), caches a 48x48 bilinearly-interpolated glow texture, and
// drives smooth focus lift, scale expansion, 2-layer drop shadow, ambient glow, and crisp inner
// rim highlight.
#pragma once

#include "wnk/async/async.hpp"
#include "wnk/image/image.hpp"
#include "wnk/render/renderer.hpp"
#include "wnk/ui/anim.hpp"
#include "wnk/ui/ui.hpp"

#include <cstdint>
#include <string>

namespace csweb::ui::glow {

struct Palette {
    wnk::render::Color tl;
    wnk::render::Color tr;
    wnk::render::Color bl;
    wnk::render::Color br;
};

// Theme-harmonious multi-color palette used for controls and posters without artwork yet.
Palette default_palette();

// Multi-color palette derived from a single base colour (e.g. profile avatar colour).
Palette tinted_palette(wnk::render::Color base);

// Extracts a 4-quadrant vibrancy-weighted palette from `src` with saturation boost and a
// dark-poster luminance floor. Returns default_palette() if `src` is empty or invalid.
Palette extract_palette(const wnk::image::ImageRGBA &src);

// Called once at startup alongside glass::init.
void init(wnk::image::ImageService *images, wnk::async::WorkerPool *pool, wnk::async::MainDispatcher *main);

// Resolves and caches a poster URL's 4-corner Palette asynchronously off the main thread.
class PosterPalette {
 public:
    PosterPalette() = default;
    ~PosterPalette();
    PosterPalette(const PosterPalette &) = delete;
    PosterPalette &operator=(const PosterPalette &) = delete;

    void set_url(const std::string &url);
    const Palette &palette() const { return palette_; }
    uint64_t version() const { return version_; }

 private:
    std::string url_;
    Palette palette_ = default_palette();
    uint64_t version_ = 1;
    wnk::image::ImageTicket ticket_ = 0;
    wnk::async::Lifetime life_;
};

// Per-widget focus depth + multi-color glow state and texture cache.
class Effect {
 public:
    Effect() = default;
    ~Effect();
    Effect(const Effect &) = delete;
    Effect &operator=(const Effect &) = delete;

    void set_palette(const Palette &p);
    void set_lift(float px) { lift_ = px; }
    void set_expand(float px) { expand_ = px; }
    void set_spread(float px) { spread_ = px; }
    void set_glow_alpha(float a) { glow_alpha_ = a; }
    void set_rim_alpha(float a) { rim_alpha_ = a; }
    void set_shadow_alpha(float a) { shadow_alpha_ = a; }

    void update(float dt, bool focused);
    void update(wnk::ui::View &view, float dt, bool focused);

    float progress() const;
    wnk::Rect expanded(const wnk::Rect &rect) const;

    void draw_under(wnk::ui::Ui &ui, const wnk::Rect &rect, float radius);
    void draw_over(wnk::ui::Ui &ui, const wnk::Rect &rect, float radius) const;

 private:
    Palette palette_ = default_palette();
    wnk::ui::Smoothed focus_t_{0.0f, 0.0f, 14.0f, 0.0f};  // 0..100 for fine settling
    float lift_ = 6.0f;
    float expand_ = 4.0f;
    float spread_ = 28.0f;
    float glow_alpha_ = 0.0f;
    float rim_alpha_ = 0.0f;
    float shadow_alpha_ = 0.0f;
};

}  // namespace csweb::ui::glow
