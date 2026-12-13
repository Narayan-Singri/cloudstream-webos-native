// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "ui/theme/theme.hpp"
#include "ui/widgets/glass.hpp"
#include "ui/widgets/icons.hpp"

#include "wnk/ui/ui.hpp"
#include "wnk/ui/widgets.hpp"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace csweb::ui {

/// Shared FLIP-morphing dropdown squircle window used by Library's SortDropdown and Home's SourceDropdown.
/// Animates from an anchor pill's frame/radius into a fixed-size right-aligned squircle, using flat NAV GLASS
/// during the morph and staging glass::Surface (backdrop blur) after settling.
class MorphDropdown : public wnk::ui::View {
 public:
    static constexpr float kDefaultCornerRadius = 28.0f;
    static constexpr float kRowHeight = 60.0f;

    /// Scrollable vertical list container with wheel and remote Up/Down focus-following scrolling.
    class ScrollList : public wnk::ui::View {
     public:
        explicit ScrollList(float row_height = kRowHeight, float pad_x = 12.0f, float pad_y = 10.0f);

        void set_items_count(size_t n) { item_count_ = n; }
        void set_row_height(float h) { row_height_ = h; }
        void set_scroll_target(float y, bool immediate = false);
        void ensure_index_visible(size_t idx, bool immediate);
        void request_initial_scroll(size_t idx) { pending_initial_idx_ = idx; }

        float scroll_target() const { return scroll_target_; }
        float scroll_y() const { return scroll_y_; }
        float viewport_h() const { return std::max(0.0f, frame().h - pad_y_ * 2.0f); }
        float content_h() const { return static_cast<float>(children().size()) * row_height_; }
        float max_scroll() const { return std::max(0.0f, content_h() - viewport_h()); }
        bool can_scroll_up() const { return scroll_y_ > 2.0f; }
        bool can_scroll_down() const { return scroll_y_ < max_scroll() - 2.0f; }

        bool handle_wheel(wnk::ui::Ui &ui, float notches) { return on_wheel(ui, notches); }

        bool clips_children() const override { return true; }
        wnk::Point scroll_offset() const override { return {0.0f, scroll_y_}; }

     protected:
        void layout_content(wnk::ui::Ui &ui, const wnk::Rect &c) override;
        void on_descendant_focused(wnk::ui::Ui &ui, wnk::ui::View *child, wnk::ui::View *focused) override;
        bool on_action(wnk::ui::Ui &ui, const wnk::input::ActionEvent &e) override;
        bool on_wheel(wnk::ui::Ui &ui, float notches) override;
        void update(wnk::ui::Ui &ui, float dt) override;

     private:
        size_t item_count_ = 0;
        float row_height_ = kRowHeight;
        float pad_x_ = 12.0f;
        float pad_y_ = 10.0f;
        float scroll_y_ = 0.0f;
        float scroll_target_ = 0.0f;
        std::optional<size_t> pending_initial_idx_;
    };

    /// Reusable single-line list row with optional left icon, NAV SELECTED pill, and 150ms hover depth effect.
    class OptionRow : public wnk::ui::View {
     public:
        OptionRow(std::string label, std::string icon_name, bool selected, wnk::ui::ClickHandler on_click);

        void set_selected(bool on) { selected_ = on; }
        bool selected() const { return selected_; }
        void set_pill_selected_style(bool on) { pill_selected_ = on; }

     protected:
        wnk::Size measure_content(wnk::ui::Ui &ui, wnk::Size available) override;
        bool on_action(wnk::ui::Ui &ui, const wnk::input::ActionEvent &e) override;
        void layout_content(wnk::ui::Ui &ui, const wnk::Rect &c) override;
        void update(wnk::ui::Ui &ui, float dt) override;
        void draw(wnk::ui::Ui &ui) override;

     private:
        std::string label_;
        bool has_icon_ = false;
        bool selected_ = false;
        bool pill_selected_ = false;
        wnk::ui::ClickHandler on_click_;
        IconView *chev_shadow_ = nullptr;
        IconView *chev_ = nullptr;
        IconView *icon_ = nullptr;
        float hover_t_ = 0.0f;
    };

    explicit MorphDropdown(wnk::ui::View &anchor, float corner_radius = kDefaultCornerRadius);

    bool is_open() const { return target_open_; }
    bool is_settled() const { return settled_; }
    float content_alpha() const { return content_alpha_; }
    void set_on_open_changed(std::function<void(bool)> cb) { on_open_changed_ = std::move(cb); }

    void set_anchor(wnk::ui::View *anchor) { anchor_ = anchor; }
    wnk::ui::View &anchor() const { return *anchor_; }

    void open_morph(wnk::ui::Ui &ui);
    void close_morph(wnk::ui::Ui &ui);

 protected:
    virtual wnk::Rect compute_target_rect() const = 0;
    virtual void layout_body(wnk::ui::Ui &ui, const wnk::Rect &panel_rect) = 0;
    virtual void update_body(wnk::ui::Ui &ui, float dt, float content_alpha) = 0;

    wnk::ui::View &body() { return *body_; }

    bool on_action(wnk::ui::Ui &ui, const wnk::input::ActionEvent &e) override;
    void layout_content(wnk::ui::Ui &ui, const wnk::Rect &c) override;
    void update(wnk::ui::Ui &ui, float dt) override;
    void draw(wnk::ui::Ui &ui) override;

 private:
    class BackdropView;
    class BodyView;
    wnk::ui::View *anchor_ = nullptr;
    float corner_radius_ = kDefaultCornerRadius;
    BackdropView *backdrop_ = nullptr;
    wnk::ui::View *body_ = nullptr;
    bool target_open_ = false;
    bool settled_ = false;
    float anim_t_ = 0.0f;
    float blur_fade_t_ = 0.0f;
    float content_alpha_ = 0.0f;
    glass::Surface surface_;
    std::function<void(bool)> on_open_changed_;
};

}  // namespace csweb::ui
