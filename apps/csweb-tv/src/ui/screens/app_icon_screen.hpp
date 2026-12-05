// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "app/router.hpp"

#include "wnk/ui/navigation.hpp"

#include <vector>

namespace csweb::ui {

class AppIconScreen : public wnk::ui::Screen {
 public:
    explicit AppIconScreen(app::Services &s);
    void on_show(wnk::ui::Ui &ui) override;

 private:
    void select_icon(wnk::ui::Ui &ui, int index);
    void move_focus(wnk::ui::Ui &ui, int delta);

    app::Services &s_;
    std::vector<wnk::ui::View *> tiles_;
    int selected_index_ = 2;  // Smoke (default)
};

}  // namespace csweb::ui
