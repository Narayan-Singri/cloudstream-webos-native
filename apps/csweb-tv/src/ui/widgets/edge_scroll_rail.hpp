// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "wnk/ui/collection.hpp"
#include "wnk/ui/ui.hpp"

#include <cstddef>

namespace csweb::ui {

/// Horizontal CollectionView with 1-tile-at-a-time Magic Remote pointer edge-zone stepping.
class EdgeScrollRail : public wnk::ui::CollectionView {
 public:
    explicit EdgeScrollRail(wnk::Size cell, float spacing = 28.0f);

    void set_edge_scroll_enabled(bool enabled) {
        edge_scroll_enabled_ = enabled;
        if (!enabled) {
            hover_side_ = 0;
            dwell_ms_ = 0.0;
        }
    }

    void set_cull_margin(float m) { cull_margin_ = m; }

 protected:
    void update(wnk::ui::Ui &ui, float dt) override;
    void draw(wnk::ui::Ui &ui) override;
    void draw_over(wnk::ui::Ui &ui) override;

 private:
    float cell_w_ = 0.0f;
    float spacing_ = 28.0f;
    float cull_margin_ = 360.0f;
    bool culled_ = false;
    bool edge_scroll_enabled_ = true;
    int hover_side_ = 0;
    double dwell_ms_ = 0.0;
    bool stepped_once_ = false;
    std::size_t step_idx_ = 0;
};

} // namespace csweb::ui
