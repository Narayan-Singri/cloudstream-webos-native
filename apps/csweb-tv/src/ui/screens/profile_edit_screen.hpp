// SPDX-License-Identifier: GPL-3.0-or-later
//
// Part 1 profile management popups & Page 2 (Create / Edit profile):
//   - POPUP A: confirm_delete_profile (POPUP STYLE, Cancel focused first, stronger Delete outline)
//   - POPUP B: open_pin_popup_verify / open_pin_popup_set (POPUP STYLE, 4 dots, 0-9 + SVG backspace
//              keypad, direct remote number-key typing, 5-attempt 30s lockout)
//   - PAGE 2:  ProfileEditScreen (shared blurred backdrop, 3 white-bordered SectionBoxes with legend
//              titles: Name pill, Profile Icon with 6-col wrapping 120px Art grid & 120px Initials,
//              Privacy & Security with iOS green toggle & expanding passcode pill).
#pragma once

#include "app/router.hpp"
#include "profiles/profiles.hpp"

#include "wnk/ui/navigation.hpp"
#include "wnk/ui/widgets.hpp"

#include <functional>
#include <string>
#include <vector>

namespace csweb::ui {

class PillButton;

// POPUP A: Delete profile confirmation (POPUP STYLE).
void confirm_delete_profile(wnk::ui::Ui &ui, const std::string &profile_name,
                            std::function<void(wnk::ui::Ui &)> on_delete);

// POPUP B: PIN entry (verify mode) or 2-step PIN creation (set mode).
void open_pin_popup_verify(wnk::ui::Ui &ui, app::Services &s, int key_index, const std::string &profile_name,
                           std::function<void(wnk::ui::Ui &)> on_unlocked);

void open_pin_popup_set(wnk::ui::Ui &ui, std::function<void(wnk::ui::Ui &, const std::string &pin)> on_set);

// PAGE 2: Create / Edit profile. `edit_key_index < 0` => Create mode; `>= 0` => Edit mode.
class ProfileEditScreen : public wnk::ui::Screen {
 public:
    ProfileEditScreen(app::Services &s, int edit_key_index, std::function<void(wnk::ui::Ui &)> on_saved = {});
    ~ProfileEditScreen() override;

    void on_show(wnk::ui::Ui &ui) override;
    void on_hide(wnk::ui::Ui &ui) override;
    bool on_back(wnk::ui::Ui &ui) override;

 protected:
    void update(wnk::ui::Ui &ui, float dt) override;

 private:
    bool is_edit() const { return edit_key_ >= 0; }
    bool has_unsaved_changes() const;
    void refresh_avatar_selection();
    void refresh_pin_ui();
    void save_and_close(wnk::ui::Ui &ui);
    void cancel_and_close(wnk::ui::Ui &ui);

    app::Services &s_;
    int edit_key_ = -1;
    std::function<void(wnk::ui::Ui &)> on_saved_;

    // Working state
    profiles::AvatarType avatar_type_ = profiles::AvatarType::Initials;
    int art_id_ = 1;
    int initials_color_ = 0;
    bool pin_enabled_ = false;
    bool had_existing_pin_ = false;
    std::string new_pin_;
    float pin_expand_t_ = 0.0f;

    // Initial snapshot for unsaved-changes prompt
    std::string orig_name_;
    profiles::AvatarType orig_avatar_type_ = profiles::AvatarType::Initials;
    int orig_art_id_ = 1;
    int orig_initials_color_ = 0;
    bool orig_pin_enabled_ = false;

    // UI refs
    wnk::ui::TextField *name_field_ = nullptr;
    wnk::ui::Label *name_error_ = nullptr;
    std::vector<wnk::ui::View *> art_circles_;
    std::vector<wnk::ui::View *> init_circles_;
    wnk::ui::View *pin_toggle_ = nullptr;
    wnk::ui::Column *passcode_box_ = nullptr;
    PillButton *passcode_btn_ = nullptr;
    wnk::ui::Label *passcode_status_ = nullptr;
    wnk::ui::Label *passcode_error_ = nullptr;
    PillButton *cancel_btn_ = nullptr;
    PillButton *save_btn_ = nullptr;
    std::string last_typed_name_;
};

}  // namespace csweb::ui
