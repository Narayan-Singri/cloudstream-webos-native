// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apple TV-style depth poster card: wraps wnk::ui::Card with true rounded corners (theme::kTileRadius),
// smooth focus scale, subtle elevation lift, thin white focus edge, and soft drop shadow on focus.
#pragma once

#include "ui/widgets/glow.hpp"

#include "wnk/async/async.hpp"
#include "wnk/image/image.hpp"
#include "wnk/render/renderer.hpp"
#include "wnk/ui/widgets.hpp"

#include <memory>
#include <string>
#include <vector>

namespace csweb::ui {

class PosterCard : public wnk::ui::Card {
 public:
    PosterCard(std::string title, std::string image_url, std::string subtitle = {});
    ~PosterCard() override;

 protected:
    void layout_content(wnk::ui::Ui &ui, const wnk::Rect &content) override;
    void update(wnk::ui::Ui &ui, float dt) override;
    void draw(wnk::ui::Ui &ui) override;
    void draw_over(wnk::ui::Ui &ui) override;

 private:
    void apply_scale(wnk::ui::Ui &ui);
    void request_rounded_image(int dst_w, int dst_h);

    std::string image_url_;
    wnk::Rect base_image_rect_{};
    bool has_base_rect_ = false;
    bool was_scaled_ = false;
    float last_t_ = -1.0f;
    glow::Effect depth_;

    int req_w_ = 0, req_h_ = 0;
    wnk::image::ImageTicket ticket_ = 0;
    std::shared_ptr<std::vector<uint8_t>> rounded_rgba_;
    int tex_w_ = 0, tex_h_ = 0;
    bool tex_dirty_ = false;
    wnk::render::Renderer *renderer_ = nullptr;
    wnk::render::TextureId tex_ = wnk::render::kNoTexture;
    wnk::async::Lifetime life_;
};

}  // namespace csweb::ui
