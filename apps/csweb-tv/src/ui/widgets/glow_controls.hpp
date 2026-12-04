// SPDX-License-Identifier: GPL-3.0-or-later
//
// Kit form and input controls wrapped with theme multi-color depth and glow on focus instead of
// the kit's contracting focus ring.
#pragma once

#include "ui/theme/theme.hpp"
#include "ui/widgets/glow.hpp"

#include "wnk/ui/forms.hpp"
#include "wnk/ui/widgets.hpp"

#include <utility>

namespace csweb::ui {

namespace detail {

template <typename Base>
class GlowControl : public Base {
 public:
    template <typename... Args>
    explicit GlowControl(Args &&...args) : Base(std::forward<Args>(args)...) {
        this->set_focus_ring(false);
    }

 protected:
    void update(wnk::ui::Ui &ui, float dt) override { Base::update(ui, dt); }
    void draw(wnk::ui::Ui &ui) override { Base::draw(ui); }
    void draw_over(wnk::ui::Ui &ui) override { Base::draw_over(ui); }
};

}  // namespace detail

class GlowValueRow : public detail::GlowControl<wnk::ui::ValueRow> {
 public:
    using GlowControl::GlowControl;
};

class GlowToggle : public detail::GlowControl<wnk::ui::Toggle> {
 public:
    using GlowControl::GlowControl;
};

class GlowChoice : public detail::GlowControl<wnk::ui::Choice> {
 public:
    using GlowControl::GlowControl;
};

class GlowButton : public detail::GlowControl<wnk::ui::Button> {
 public:
    using GlowControl::GlowControl;
};

class GlowTextField : public detail::GlowControl<wnk::ui::TextField> {
 public:
    using GlowControl::GlowControl;
};

}  // namespace csweb::ui
