// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/widgets/edge_scroll_rail.hpp"

#include "ui/theme/home_tokens.hpp"
#include "ui/theme/theme.hpp"

#include <cmath>

namespace csweb::ui {

using namespace wnk::ui;

EdgeScrollRail::EdgeScrollRail(wnk::Size cell, float spacing)
    : CollectionView(Axis::Horizontal, 1, cell, spacing), cell_w_(cell.w), spacing_(spacing) {}

void EdgeScrollRail::update(Ui &ui, float dt) {
    CollectionView::update(ui, dt);
    if (!edge_scroll_enabled_ || count() <= 1 || !visible() || ui.top_dialog() != nullptr ||
        ui.text_input_view() != nullptr) {
        hover_side_ = 0;
        dwell_ms_ = 0.0;
        return;
    }
    const wnk::Rect sr = screen_rect();
    const float total_w = static_cast<float>(count()) * cell_w_ + static_cast<float>(count() - 1) * spacing_;
    if (sr.w > 0.0f && total_w <= sr.w) {
        hover_side_ = 0;
        dwell_ms_ = 0.0;
        return;
    }
    int new_side = 0;
    if (ui.pointer_active()) {
        const wnk::Point pt = ui.pointer_position();
        if (pt.y >= sr.y && pt.y <= sr.y + sr.h && pt.x >= sr.x && pt.x <= sr.x + sr.w) {
            const float edge_w = 1920.0f * home_tokens::kRowEdgeZoneRatio;
            if (pt.x <= edge_w && step_idx_ > 0) new_side = -1;
            else if (pt.x >= 1920.0f - edge_w && step_idx_ + 1 < count()) new_side = 1;
        }
    }
    if (is_ancestor_of(ui.focused()) || ui.is_focused(this)) {
        step_idx_ = focused_index();
    }
    if (new_side != hover_side_) {
        hover_side_ = new_side;
        dwell_ms_ = 0.0;
        stepped_once_ = false;
    } else if (hover_side_ != 0) {
        if (std::fabs(scroll_position() - scroll_target()) > 6.0f) return;
        dwell_ms_ += static_cast<double>(dt) * 1000.0;
        const double wait = stepped_once_ ? home_tokens::kRowEdgeStepMs : home_tokens::kRowEdgeDwellMs;
        if (dwell_ms_ >= wait) {
            dwell_ms_ = 0.0;
            stepped_once_ = true;
            if (hover_side_ < 0 && step_idx_ > 0) --step_idx_;
            else if (hover_side_ > 0 && step_idx_ + 1 < count()) ++step_idx_;
            if (is_ancestor_of(ui.focused()) || ui.is_focused(this)) {
                focus_index(ui, step_idx_);
            } else {
                scroll_to_index(step_idx_, true);
            }
        }
    }
}

void EdgeScrollRail::draw_over(Ui &ui) {
    CollectionView::draw_over(ui);
    if (hover_side_ == 0) return;
    const wnk::Rect f = frame();
    auto &r = ui.renderer();
    const float btn = 52.0f;
    const float x = (hover_side_ < 0) ? (f.x + 20.0f) : (f.x + f.w - 20.0f - btn);
    const float y = f.y + (f.h - btn) * 0.5f - 24.0f;
    r.fill_rect({x, y, btn, btn}, ui.fade(theme::Color::hex(0xD8DCE244)), btn * 0.5f);
    r.stroke_rect({x, y, btn, btn}, ui.fade(theme::Color::hex(0xFFFFFF66)), 1.5f, btn * 0.5f);
    const wnk::render::TextStyle ts{ui.theme().bold, 26.0f, ui.fade(home_tokens::kWhite)};
    const char *glyph = (hover_side_ < 0) ? "<" : ">";
    const float gw = r.measure_text(ts, glyph);
    r.draw_text(ts, {x + (btn - gw) * 0.5f, y + (btn - r.line_height(ts)) * 0.5f + r.ascent(ts)}, glyph);
}

} // namespace csweb::ui
