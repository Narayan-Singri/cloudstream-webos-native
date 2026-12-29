// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/widgets/poster_card.hpp"

#include "ui/theme/theme.hpp"
#include "ui/widgets/glass.hpp"

#include "wnk/ui/ui.hpp"

#include <algorithm>
#include <cmath>

namespace csweb::ui {

using namespace wnk::ui;

namespace {
constexpr float kFocusScale = 1.065f;

// Cover-crops `src` into `dst_w x dst_h` RGBA and applies an anti-aliased rounded-rect alpha mask.
std::vector<uint8_t> cover_round_rgba(const wnk::image::ImageRGBA &src, int dst_w, int dst_h, float radius) {
    std::vector<uint8_t> out(static_cast<size_t>(dst_w) * dst_h * 4, 0);
    if (src.width <= 0 || src.height <= 0 || dst_w <= 0 || dst_h <= 0) return out;
    if (src.pixels.size() < static_cast<size_t>(src.width) * src.height * 4) return out;

    const float scale = std::max(static_cast<float>(dst_w) / src.width, static_cast<float>(dst_h) / src.height);
    const float ox = (dst_w - src.width * scale) * 0.5f;
    const float oy = (dst_h - src.height * scale) * 0.5f;
    const float r = std::min(radius, std::min(dst_w, dst_h) * 0.5f);
    const float hw = dst_w * 0.5f;
    const float hh = dst_h * 0.5f;

    for (int y = 0; y < dst_h; ++y) {
        const float sy = std::clamp((y + 0.5f - oy) / scale - 0.5f, 0.0f, static_cast<float>(src.height - 1));
        const int y0 = static_cast<int>(sy);
        const int y1 = std::min(y0 + 1, src.height - 1);
        const float fy = sy - y0;
        const float cy = y + 0.5f;
        const float dy = std::fabs(cy - hh) - (hh - r);

        for (int x = 0; x < dst_w; ++x) {
            float cov = 1.0f;
            if (dy > -1.5f) {
                const float cx = x + 0.5f;
                const float dx = std::fabs(cx - hw) - (hw - r);
                if (dx > -1.5f) {
                    const float d = std::hypot(std::max(dx, 0.0f), std::max(dy, 0.0f)) +
                                    std::min(std::max(dx, dy), 0.0f) - r;
                    cov = std::clamp(0.5f - d, 0.0f, 1.0f);
                }
            }
            if (cov <= 0.0f) continue;

            const float sx = std::clamp((x + 0.5f - ox) / scale - 0.5f, 0.0f, static_cast<float>(src.width - 1));
            const int x0 = static_cast<int>(sx);
            const int x1 = std::min(x0 + 1, src.width - 1);
            const float fx = sx - x0;

            const uint8_t *p00 = &src.pixels[(static_cast<size_t>(y0) * src.width + x0) * 4];
            const uint8_t *p10 = &src.pixels[(static_cast<size_t>(y0) * src.width + x1) * 4];
            const uint8_t *p01 = &src.pixels[(static_cast<size_t>(y1) * src.width + x0) * 4];
            const uint8_t *p11 = &src.pixels[(static_cast<size_t>(y1) * src.width + x1) * 4];

            uint8_t *o = &out[(static_cast<size_t>(y) * dst_w + x) * 4];
            for (int c = 0; c < 3; ++c) {
                const float top = p00[c] + (p10[c] - p00[c]) * fx;
                const float bot = p01[c] + (p11[c] - p01[c]) * fx;
                o[c] = static_cast<uint8_t>(std::lround(top + (bot - top) * fy));
            }
            const float a_top = p00[3] + (p10[3] - p00[3]) * fx;
            const float a_bot = p01[3] + (p11[3] - p01[3]) * fx;
            const float a = a_top + (a_bot - a_top) * fy;
            o[3] = static_cast<uint8_t>(std::lround(a * cov));
        }
    }
    return out;
}
}  // namespace

PosterCard::PosterCard(std::string title, std::string image_url, std::string subtitle)
    : Card(std::move(title), image_url, std::move(subtitle)), image_url_(std::move(image_url)) {
    set_focus_ring(false);
    radius_ = theme::kTileRadius;
    depth_.set_lift(3.0f);
    depth_.set_expand(0.0f);
    depth_.set_shadow_alpha(1.0f);
    if (glass::images() != nullptr) {
        image().set_visible(false);
    }
}

PosterCard::~PosterCard() {
    if (ticket_ != 0 && glass::images() != nullptr) {
        glass::images()->cancel(ticket_);
    }
    if (renderer_ != nullptr && tex_ != wnk::render::kNoTexture) {
        renderer_->destroy_texture(tex_);
    }
}

void PosterCard::request_rounded_image(int dst_w, int dst_h) {
    if (image_url_.empty() || dst_w <= 0 || dst_h <= 0) return;
    if (req_w_ == dst_w && req_h_ == dst_h) return;
    req_w_ = dst_w;
    req_h_ = dst_h;
    auto *imgs = glass::images();
    auto *pool = glass::pool();
    auto *main = glass::main_dispatcher();
    if (!imgs || !pool || !main) return;
    if (ticket_ != 0) imgs->cancel(ticket_);
    const std::string url = image_url_;
    const float rad = theme::kTileRadius;
    ticket_ = imgs->request({url, dst_w, dst_h}, life_.weak(),
                            [this, pool, main, dst_w, dst_h, rad](wnk::image::ImageResult r) {
                                ticket_ = 0;
                                if (r.error != wnk::image::ImageError::None || !r.image) return;
                                std::shared_ptr<const wnk::image::ImageRGBA> src = r.image;
                                wnk::async::run_then_post<std::shared_ptr<std::vector<uint8_t>>>(
                                    *pool, *main, life_.weak(), {},
                                    [src, dst_w, dst_h, rad](const wnk::async::CancellationToken &) {
                                        return std::make_shared<std::vector<uint8_t>>(
                                            cover_round_rgba(*src, dst_w, dst_h, rad));
                                    },
                                    [this, dst_w, dst_h](std::shared_ptr<std::vector<uint8_t>> rgba) {
                                        rounded_rgba_ = std::move(rgba);
                                        tex_w_ = dst_w;
                                        tex_h_ = dst_h;
                                        tex_dirty_ = true;
                                    });
                            });
}

void PosterCard::apply_scale(Ui &ui) {
    if (!has_base_rect_) return;
    const float t = depth_.progress();
    if (t <= 0.0001f) {
        if (was_scaled_) {
            image().layout(ui, base_image_rect_);
            was_scaled_ = false;
        }
        return;
    }
    const float s = 1.0f + (kFocusScale - 1.0f) * t;
    const float dw = base_image_rect_.w * (s - 1.0f);
    const float dh = base_image_rect_.h * (s - 1.0f);
    const wnk::Rect scaled{base_image_rect_.x - dw * 0.5f, base_image_rect_.y - dh * 0.60f,
                           base_image_rect_.w + dw, base_image_rect_.h + dh};
    image().layout(ui, scaled);
    was_scaled_ = true;
}

void PosterCard::layout_content(Ui &ui, const wnk::Rect &content) {
    Card::layout_content(ui, content);
    base_image_rect_ = image().frame();
    has_base_rect_ = true;
    was_scaled_ = false;
    apply_scale(ui);
    if (glass::images() != nullptr) {
        request_rounded_image(static_cast<int>(std::lround(base_image_rect_.w)),
                              static_cast<int>(std::lround(base_image_rect_.h)));
    }
}

void PosterCard::update(Ui &ui, float dt) {
    Card::update(ui, dt);
    depth_.update(*this, dt, ui.is_focused(this));
    const float t = depth_.progress();
    if (std::fabs(t - last_t_) > 0.0001f) {
        last_t_ = t;
        apply_scale(ui);
    }
}

void PosterCard::draw(Ui &ui) {
    const wnk::Rect img_r = image().frame();
    depth_.draw_under(ui, img_r, theme::kTileRadius);

    if (glass::images() != nullptr) {
        auto &r = ui.renderer();
        if (tex_dirty_ && rounded_rgba_ && tex_w_ > 0 && tex_h_ > 0) {
            if (renderer_ != &r || tex_ == wnk::render::kNoTexture) {
                if (renderer_ != nullptr && tex_ != wnk::render::kNoTexture) {
                    renderer_->destroy_texture(tex_);
                }
                renderer_ = &r;
                tex_ = r.create_texture(tex_w_, tex_h_, rounded_rgba_->data());
            } else if (!r.update_texture(tex_, tex_w_, tex_h_, rounded_rgba_->data())) {
                r.destroy_texture(tex_);
                tex_ = r.create_texture(tex_w_, tex_h_, rounded_rgba_->data());
            }
            tex_dirty_ = false;
        }
        if (tex_ != wnk::render::kNoTexture) {
            r.draw_image(tex_, img_r, ui.fade(theme::Color::hex(0xFFFFFFFF)));
        } else {
            r.fill_rect(img_r, ui.fade(theme::kPlaceholder), theme::kTileRadius);
        }
    }
    Card::draw(ui);
}

void PosterCard::draw_over(Ui &ui) {
    Card::draw_over(ui);
    const float t = depth_.progress();
    if (t > 0.01f) {
        const wnk::Rect img_r = image().frame();
        ui.renderer().stroke_rect(img_r, ui.fade(theme::Color::hex(0xFFFFFFFF).with_alpha(0.90f * t)), 2.5f,
                                  theme::kTileRadius);
    }
}

}  // namespace csweb::ui
