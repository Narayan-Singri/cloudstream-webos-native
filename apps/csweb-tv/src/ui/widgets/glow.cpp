// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/widgets/glow.hpp"

#include "ui/theme/theme.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace csweb::ui::glow {

namespace {
wnk::image::ImageService *g_images = nullptr;
wnk::async::WorkerPool *g_pool = nullptr;
wnk::async::MainDispatcher *g_main = nullptr;

// Main-thread URL -> extracted Palette cache so scrolled-off cards reuse palettes immediately.
std::unordered_map<std::string, Palette> g_palette_cache;

float clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }

wnk::render::Color mix_color(const wnk::render::Color &a, const wnk::render::Color &b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}

wnk::render::Color boost_and_floor(wnk::render::Color c, const wnk::render::Color &fallback) {
    // Saturation boost around perceived luminance.
    const float lum = 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
    constexpr float kSatBoost = 1.40f;
    float r = clamp01(lum + (c.r - lum) * kSatBoost);
    float g = clamp01(lum + (c.g - lum) * kSatBoost);
    float b = clamp01(lum + (c.b - lum) * kSatBoost);

    // Dark-poster luminance floor so dark artwork still casts a visible atmospheric glow.
    const float new_lum = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    const float max_c = std::max({r, g, b});
    constexpr float kMinLum = 0.28f;
    if (max_c < 0.06f) {
        // Near-pure black quadrant: blend toward the theme fallback so the glow stays visible.
        return mix_color(fallback, {r, g, b, 1.0f}, 0.25f);
    }
    if (new_lum < kMinLum) {
        const float scale = std::min(4.5f, kMinLum / std::max(new_lum, 0.04f));
        r = clamp01(r * scale);
        g = clamp01(g * scale);
        b = clamp01(b * scale);
        const float lifted_lum = 0.2126f * r + 0.7152f * g + 0.0722f * b;
        if (lifted_lum < kMinLum) {
            const float add = kMinLum - lifted_lum;
            r = clamp01(r + add);
            g = clamp01(g + add);
            b = clamp01(b + add);
        }
    }
    return {r, g, b, 1.0f};
}

wnk::render::Color sample_quadrant(const wnk::image::ImageRGBA &src, int x0, int y0, int x1, int y1,
                                   const wnk::render::Color &fallback) {
    const int qw = std::max(1, x1 - x0);
    const int qh = std::max(1, y1 - y0);
    const int step_x = std::max(1, qw / 16);
    const int step_y = std::max(1, qh / 16);

    double sum_r = 0.0, sum_g = 0.0, sum_b = 0.0, sum_w = 0.0;
    for (int y = y0; y < y1; y += step_y) {
        const uint8_t *row = &src.pixels[static_cast<size_t>(y) * src.width * 4];
        for (int x = x0; x < x1; x += step_x) {
            const float a = row[x * 4 + 3] / 255.0f;
            if (a < 0.1f) continue;
            const float r = row[x * 4 + 0] / 255.0f;
            const float g = row[x * 4 + 1] / 255.0f;
            const float b = row[x * 4 + 2] / 255.0f;
            const float max_c = std::max({r, g, b});
            const float min_c = std::min({r, g, b});
            const float sat = max_c > 1e-4f ? (max_c - min_c) / max_c : 0.0f;
            const float lum = 0.2126f * r + 0.7152f * g + 0.0722f * b;
            const float lum_w = (lum > 0.05f && lum < 0.92f) ? 1.0f : 0.25f;
            const double w = (0.15 + static_cast<double>(sat) * sat * 2.5) * lum_w * a;
            sum_r += r * w;
            sum_g += g * w;
            sum_b += b * w;
            sum_w += w;
        }
    }
    if (sum_w <= 1e-4) return fallback;
    const wnk::render::Color avg{static_cast<float>(sum_r / sum_w), static_cast<float>(sum_g / sum_w),
                                 static_cast<float>(sum_b / sum_w), 1.0f};
    return boost_and_floor(avg, fallback);
}
}  // namespace

Palette default_palette() {
    return {
        theme::kAccent,                      // top-left: light accent blue
        wnk::render::Color::hex(0x5B6CFFFF),  // top-right: indigo
        wnk::render::Color::hex(0x2FA88BFF),  // bottom-left: teal
        wnk::render::Color::hex(0x8E5BD6FF),  // bottom-right: violet
    };
}

Palette tinted_palette(wnk::render::Color base) {
    const wnk::render::Color bright{clamp01(base.r * 1.18f + 0.08f), clamp01(base.g * 1.18f + 0.08f),
                                    clamp01(base.b * 1.18f + 0.08f), 1.0f};
    const wnk::render::Color cool = mix_color(base, theme::kAccent, 0.35f);
    const wnk::render::Color warm = mix_color(base, wnk::render::Color::hex(0x8E5BD6FF), 0.28f);
    return {bright, cool, warm, base.with_alpha(1.0f)};
}

Palette extract_palette(const wnk::image::ImageRGBA &src) {
    const Palette def = default_palette();
    if (src.width <= 0 || src.height <= 0 ||
        src.pixels.size() < static_cast<size_t>(src.width) * src.height * 4) {
        return def;
    }
    const int mx = std::max(1, src.width / 2);
    const int my = std::max(1, src.height / 2);
    const int x1_l = mx;
    const int x0_r = src.width > 1 ? mx : 0;
    const int y1_t = my;
    const int y0_b = src.height > 1 ? my : 0;
    return {
        sample_quadrant(src, 0, 0, x1_l, y1_t, def.tl),
        sample_quadrant(src, x0_r, 0, src.width, y1_t, def.tr),
        sample_quadrant(src, 0, y0_b, x1_l, src.height, def.bl),
        sample_quadrant(src, x0_r, y0_b, src.width, src.height, def.br),
    };
}

void init(wnk::image::ImageService *images, wnk::async::WorkerPool *pool, wnk::async::MainDispatcher *main) {
    g_images = images;
    g_pool = pool;
    g_main = main;
}

PosterPalette::~PosterPalette() {
    if (ticket_ != 0 && g_images != nullptr) g_images->cancel(ticket_);
}

void PosterPalette::set_url(const std::string &url) {
    if (url == url_) return;
    url_ = url;
    if (ticket_ != 0 && g_images != nullptr) g_images->cancel(ticket_);
    ticket_ = 0;

    if (url.empty()) {
        palette_ = default_palette();
        ++version_;
        return;
    }

    if (auto it = g_palette_cache.find(url); it != g_palette_cache.end()) {
        palette_ = it->second;
        ++version_;
        return;
    }

    if (g_images == nullptr || g_pool == nullptr || g_main == nullptr) return;

    std::shared_ptr<const wnk::image::ImageRGBA> cached;
    for (int sz : {64, 0}) {
        cached = g_images->memory().get(wnk::image::ImageService::cache_key({url, sz, sz}));
        if (cached) break;
    }
    if (cached) {
        wnk::async::run_then_post<Palette>(
            *g_pool, *g_main, life_.weak(), {},
            [cached](const wnk::async::CancellationToken &) { return extract_palette(*cached); },
            [this, url](Palette p) {
                g_palette_cache[url] = p;
                if (url == url_) {
                    palette_ = p;
                    ++version_;
                }
            });
        return;
    }

    ticket_ = g_images->request({url, 64, 64}, life_.weak(), [this, url](wnk::image::ImageResult r) {
        ticket_ = 0;
        if (url != url_ || r.error != wnk::image::ImageError::None || !r.image) return;
        std::shared_ptr<const wnk::image::ImageRGBA> src = r.image;
        wnk::async::run_then_post<Palette>(
            *g_pool, *g_main, life_.weak(), {},
            [src](const wnk::async::CancellationToken &) { return extract_palette(*src); },
            [this, url](Palette p) {
                g_palette_cache[url] = p;
                if (url == url_) {
                    palette_ = p;
                    ++version_;
                }
            });
    });
}

Effect::~Effect() = default;

void Effect::set_palette(const Palette &p) {
    palette_ = p;
}

void Effect::update(float dt, bool focused) {
    focus_t_.target = focused ? 100.0f : 0.0f;
    focus_t_.step(dt);
}

void Effect::update(wnk::ui::View &view, float dt, bool focused) {
    update(dt, focused);
    view.set_translation({0.0f, -lift_ * progress()});
}

float Effect::progress() const { return clamp01(focus_t_.value * 0.01f); }

wnk::Rect Effect::expanded(const wnk::Rect &rect) const {
    const float e = expand_ * progress();
    return {rect.x - e, rect.y - e, rect.w + 2.0f * e, rect.h + 2.0f * e};
}

void Effect::draw_under(wnk::ui::Ui &ui, const wnk::Rect &rect, float radius) {
    const float t = progress();
    if (t <= 0.001f || shadow_alpha_ <= 0.001f) return;

    auto &r = ui.renderer();
    const wnk::Rect f = expanded(rect);
    const float s = t * shadow_alpha_;

    // Subtle 3-layer soft drop shadow for Apple TV-style depth elevation.
    r.fill_rect({f.x - 10.0f * t, f.y - 2.0f * t + 16.0f * t, f.w + 20.0f * t, f.h + 18.0f * t},
                ui.fade(wnk::render::Color::hex(0x000000FF).with_alpha(0.18f * s)), radius + 10.0f * t);
    r.fill_rect({f.x - 5.0f * t, f.y + 8.0f * t, f.w + 10.0f * t, f.h + 10.0f * t},
                ui.fade(wnk::render::Color::hex(0x000000FF).with_alpha(0.24f * s)), radius + 5.0f * t);
    r.fill_rect({f.x - 1.0f * t, f.y + 3.0f * t, f.w + 2.0f * t, f.h + 3.0f * t},
                ui.fade(wnk::render::Color::hex(0x000000FF).with_alpha(0.28f * s)), radius + 1.0f * t);
}

void Effect::draw_over(wnk::ui::Ui &, const wnk::Rect &, float) const {}

}  // namespace csweb::ui::glow
