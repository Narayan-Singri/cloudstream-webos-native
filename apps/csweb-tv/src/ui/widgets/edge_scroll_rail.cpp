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
    const wnk::Rect sr = screen_rect();
    const bool focused_here = is_ancestor_of(ui.focused()) || ui.is_focused(this);
    culled_ = !focused_here && (sr.bottom() < -cull_margin_ || sr.y > 1080.0f + cull_margin_);
    if (culled_) {
        hover_side_ = 0;
        dwell_ms_ = 0.0;
        return;
    }
    CollectionView::update(ui, dt);
    if (!edge_scroll_enabled_ || count() <= 1 || !visible() || ui.top_dialog() != nullptr ||
        ui.text_input_view() != nullptr) {
        hover_side_ = 0;
        dwell_ms_ = 0.0;
        return;
    }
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

void EdgeScrollRail::draw(Ui &ui) {
    if (culled_) return;
    CollectionView::draw(ui);
}

void EdgeScrollRail::draw_over(Ui &ui) {
    if (culled_) return;
    CollectionView::draw_over(ui);
    if (hover_side_ == 0) return;
    const wnk::Rect f = frame();
    auto &r = ui.renderer();
    const wnk::render::TextStyle ts{ui.theme().bold, 44.0f, ui.fade(home_tokens::kWhite)};
    const wnk::render::TextStyle sh{ui.theme().bold, 44.0f, ui.fade(theme::Color::hex(0x00000099))};
    const char *glyph = (hover_side_ < 0) ? "<" : ">";
    const float gw = r.measure_text(ts, glyph);
    const float x = (hover_side_ < 0) ? (f.x + 22.0f) : (f.x + f.w - 22.0f - gw);
    const float y = f.y + (f.h - r.line_height(ts)) * 0.5f + r.ascent(ts);
    r.draw_text(sh, {x + 1.5f, y + 2.0f}, glyph);
    r.draw_text(ts, {x, y}, glyph);
}

} // namespace csweb::ui
