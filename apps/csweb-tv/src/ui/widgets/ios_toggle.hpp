// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "wnk/ui/ui.hpp"

#include <functional>

namespace csweb::ui {

/// True iOS-style switch (72x44px inside 76x48px frame): OFF = #E5E5EA track + white knob;
/// ON = #34C759 green + white knob. Shared by ProfileEditScreen ("Lock Account") and SettingsScreen.
class IosToggle : public wnk::ui::View {
 public:
    IosToggle(bool initial, std::function<void(wnk::ui::Ui &, bool)> on_change);

    void set_value(bool on);
    bool value() const { return on_; }
    void toggle(wnk::ui::Ui &ui);
    void set_show_focus_ring(bool on) { show_focus_ring_ = on; }

 protected:
    wnk::Size measure_content(wnk::ui::Ui &ui, wnk::Size available) override;
    bool on_action(wnk::ui::Ui &ui, const wnk::input::ActionEvent &e) override;
    void update(wnk::ui::Ui &ui, float dt) override;
    void draw(wnk::ui::Ui &ui) override;

 private:
    bool on_ = false;
    float pos_t_ = 0.0f;
    float focus_t_ = 0.0f;
    bool show_focus_ring_ = true;
    std::function<void(wnk::ui::Ui &, bool)> on_change_;
};

}  // namespace csweb::ui
