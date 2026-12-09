// SPDX-License-Identifier: GPL-3.0-or-later
//
// PAGE 1: "Who's watching?" profile selection + Manage mode:
//   - Shared blurred current hero backdrop
//   - Profile avatars (via shared Avatar component) + circular "+" Add tile (NAV GLASS)
//   - "Manage profiles" / "Done" button bottom-right (CLEAR-HISTORY BUTTON)
//   - Manage mode: 44px NAV GLASS red-dustbin (superscript) and white-pencil (subscript) badges
//   - Locked profiles require POPUP B before opening, editing, or deleting
//   - Delete opens POPUP A confirmation; Pencil/Add opens PAGE 2 (ProfileEditScreen)
#pragma once

#include "app/router.hpp"

#include "wnk/ui/navigation.hpp"

#include <functional>

namespace csweb::ui {

class PillButton;

class ProfilesScreen : public wnk::ui::Screen {
 public:
    ProfilesScreen(app::Services &s, bool startup, std::function<void(wnk::ui::Ui &)> on_chosen = {});
    void on_show(wnk::ui::Ui &ui) override;
    bool on_back(wnk::ui::Ui &ui) override;

 private:
    void rebuild();
    void choose(wnk::ui::Ui &ui, int key_index);
    void open_create(wnk::ui::Ui &ui);
    void open_edit(wnk::ui::Ui &ui, int key_index);
    void request_delete(wnk::ui::Ui &ui, int key_index);
    void save();

    app::Services &s_;
    bool startup_;
    bool managing_ = false;
    std::function<void(wnk::ui::Ui &)> on_chosen_;
    wnk::ui::Row *tiles_ = nullptr;
    wnk::ui::Label *hint_ = nullptr;
    PillButton *manage_ = nullptr;
    wnk::ui::View *first_ = nullptr;
};

}  // namespace csweb::ui
