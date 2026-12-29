// SPDX-License-Identifier: GPL-3.0-or-later
// ui/widgets/glow & ui/widgets/top_bar: quadrant palette extraction, dark-poster luminance floor,
// focus glow tween, and 12-hour clock formatting.
#define WNK_TEST_MAIN
#include "wnk_test.hpp"

#include "ui/widgets/clock_format.hpp"
#include "ui/widgets/glow.hpp"

#include <algorithm>
#include <ctime>

using namespace csweb::ui;

namespace {
wnk::image::ImageRGBA make_quadrant_image(int w, int h, wnk::render::Color tl, wnk::render::Color tr,
                                          wnk::render::Color bl, wnk::render::Color br) {
    wnk::image::ImageRGBA img;
    img.width = w;
    img.height = h;
    img.pixels.resize(static_cast<size_t>(w) * h * 4);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const wnk::render::Color c = (y < h / 2) ? (x < w / 2 ? tl : tr) : (x < w / 2 ? bl : br);
            uint8_t *p = &img.pixels[(static_cast<size_t>(y) * w + x) * 4];
            p[0] = static_cast<uint8_t>(std::clamp(c.r, 0.0f, 1.0f) * 255.0f);
            p[1] = static_cast<uint8_t>(std::clamp(c.g, 0.0f, 1.0f) * 255.0f);
            p[2] = static_cast<uint8_t>(std::clamp(c.b, 0.0f, 1.0f) * 255.0f);
            p[3] = static_cast<uint8_t>(std::clamp(c.a, 0.0f, 1.0f) * 255.0f);
        }
    }
    return img;
}

float luminance(const wnk::render::Color &c) { return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b; }
}  // namespace

TEST("extract_palette_falls_back_on_empty_image") {
    const glow::Palette def = glow::default_palette();
    const glow::Palette got = glow::extract_palette(wnk::image::ImageRGBA{});
    CHECK(got.tl.r == def.tl.r && got.tl.g == def.tl.g && got.tl.b == def.tl.b);
    CHECK(got.br.r == def.br.r && got.br.g == def.br.g && got.br.b == def.br.b);
}

TEST("extract_palette_samples_four_quadrants_distinctly") {
    const auto img = make_quadrant_image(64, 64, {0.9f, 0.1f, 0.1f, 1.0f}, {0.1f, 0.9f, 0.1f, 1.0f},
                                         {0.1f, 0.2f, 0.9f, 1.0f}, {0.9f, 0.85f, 0.1f, 1.0f});
    const glow::Palette p = glow::extract_palette(img);
    CHECK(p.tl.r > p.tl.g && p.tl.r > p.tl.b);
    CHECK(p.tr.g > p.tr.r && p.tr.g > p.tr.b);
    CHECK(p.bl.b > p.bl.r && p.bl.b > p.bl.g);
    CHECK(p.br.r > 0.5f && p.br.g > 0.5f && p.br.b < 0.3f);
}

TEST("extract_palette_enforces_dark_poster_luminance_floor") {
    const auto dark_tinted = make_quadrant_image(64, 64, {0.08f, 0.02f, 0.02f, 1.0f}, {0.02f, 0.08f, 0.02f, 1.0f},
                                                 {0.02f, 0.02f, 0.08f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f});
    const glow::Palette p = glow::extract_palette(dark_tinted);
    CHECK(luminance(p.tl) >= 0.22f);
    CHECK(luminance(p.tr) >= 0.22f);
    CHECK(luminance(p.bl) >= 0.22f);
    CHECK(luminance(p.br) >= 0.22f);
}

TEST("effect_smoothly_animates_focus_and_expansion") {
    glow::Effect fx;
    fx.set_expand(4.0f);
    CHECK_EQ(fx.progress(), 0.0f);
    for (int i = 0; i < 10; i++) fx.update(1.0f / 60.0f, true);
    CHECK(fx.progress() > 0.5f);
    const wnk::Rect r = fx.expanded({100, 100, 200, 300});
    CHECK(r.x < 100.0f && r.w > 200.0f);
    for (int i = 0; i < 60; i++) fx.update(1.0f / 60.0f, false);
    CHECK(fx.progress() < 0.01f);
}

TEST("format_clock_12h_formats_am_pm_correctly") {
    std::tm tm{};
    tm.tm_hour = 0;
    tm.tm_min = 5;
    CHECK_EQ(format_clock_12h(tm), std::string("12:05 AM"));

    tm.tm_hour = 9;
    tm.tm_min = 10;
    CHECK_EQ(format_clock_12h(tm), std::string("9:10 AM"));

    tm.tm_hour = 12;
    tm.tm_min = 0;
    CHECK_EQ(format_clock_12h(tm), std::string("12:00 PM"));

    tm.tm_hour = 21;
    tm.tm_min = 10;
    CHECK_EQ(format_clock_12h(tm), std::string("9:10 PM"));

    tm.tm_hour = 23;
    tm.tm_min = 59;
    CHECK_EQ(format_clock_12h(tm), std::string("11:59 PM"));
}
