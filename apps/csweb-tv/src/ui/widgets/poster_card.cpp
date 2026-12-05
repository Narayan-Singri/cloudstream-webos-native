// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/widgets/poster_card.hpp"

#include "ui/theme/theme.hpp"

#include <cmath>

namespace csweb::ui {

using namespace wnk::ui;

namespace {
constexpr float kFocusScale = 1.065f;
}  // namespace

PosterCard::PosterCard(std::string title, std::string image_url, std::string subtitle)
    : Card(std::move(title), std::move(image_url), std::move(subtitle)) {
    set_focus_ring(false);
    depth_.set_lift(3.0f);
    depth_.set_expand(0.0f);
    depth_.set_shadow_alpha(1.0f);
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
    depth_.draw_under(ui, focus_bounds(), theme::kRadius);
    Card::draw(ui);
}

void PosterCard::draw_over(Ui &ui) {
    Card::draw_over(ui);
}

}  // namespace csweb::ui
