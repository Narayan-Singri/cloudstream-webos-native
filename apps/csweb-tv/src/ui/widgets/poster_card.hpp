// SPDX-License-Identifier: GPL-3.0-or-later
//
// Apple TV-style depth poster card: wraps wnk::ui::Card with smooth focus scale, subtle
// elevation lift, and soft multi-layer drop shadow on focus.
#pragma once

#include "ui/widgets/glow.hpp"

#include "wnk/ui/widgets.hpp"

#include <string>

namespace csweb::ui {

class PosterCard : public wnk::ui::Card {
 public:
    PosterCard(std::string title, std::string image_url, std::string subtitle = {});

 protected:
    void layout_content(wnk::ui::Ui &ui, const wnk::Rect &content) override;
    void update(wnk::ui::Ui &ui, float dt) override;
    void draw(wnk::ui::Ui &ui) override;
    void draw_over(wnk::ui::Ui &ui) override;

 private:
    void apply_scale(wnk::ui::Ui &ui);

    wnk::Rect base_image_rect_{};
    bool has_base_rect_ = false;
    bool was_scaled_ = false;
    float last_t_ = -1.0f;
    glow::Effect depth_;
};

}  // namespace csweb::ui
