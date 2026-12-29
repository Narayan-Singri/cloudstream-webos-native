// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shared Avatar rendering (art image or coloured initials disc) used on Page 1 (Profile selection),
// Page 2 (Create/Edit profile), and the Home nav bar's ProfileButton.
// Also provides ProfileAvatar for Page 1: normal mode, "+" Add tile (NAV GLASS), and Manage mode
// with 44px NAV GLASS superscript red-dustbin and subscript pencil badge buttons.
#pragma once

#include "profiles/profiles.hpp"
#include "ui/widgets/glass.hpp"
#include "ui/widgets/glow.hpp"
#include "ui/widgets/icons.hpp"

#include "wnk/ui/anim.hpp"
#include "wnk/ui/widgets.hpp"

#include <functional>
#include <string>

namespace csweb::ui {

std::string profile_art_url(int art_id);
void preload_profile_art(int art_id);
void release_profile_art_cache(int keep_art_id = -1);

void draw_avatar_disc(wnk::ui::Ui &ui, const wnk::Rect &disc, profiles::AvatarType type, int art_id, int initials_color,
                      const std::string &initials, float font_size);

class ProfileAvatar : public wnk::ui::View {
 public:
    enum class Badge { None, Lock, Edit };

    // Normal/Manage profile tile constructor.
    ProfileAvatar(std::string name, std::string initials, profiles::AvatarType avatar_type, int art_id,
                  int initials_color, wnk::ui::ClickHandler on_click, float size = 200);
    // "+" Add tile constructor (NAV GLASS circle + "+" icon).
    ProfileAvatar(std::string name, wnk::ui::ClickHandler on_add, float size = 200);

    ProfileAvatar &set_badge(Badge b);
    ProfileAvatar &set_manage_actions(bool managing, wnk::ui::ClickHandler on_delete, wnk::ui::ClickHandler on_edit);
    ProfileAvatar &set_current(bool on);
    ProfileAvatar &set_name(std::string name);

    wnk::ui::View *edit_button() const;
    wnk::ui::View *delete_button() const;

    std::string accessible_text() const override;

 protected:
    wnk::Size measure_content(wnk::ui::Ui &ui, wnk::Size available) override;
    bool on_action(wnk::ui::Ui &ui, const wnk::input::ActionEvent &e) override;
    void on_focus_changed(wnk::ui::Ui &ui, bool focused) override;
    void update(wnk::ui::Ui &ui, float dt) override;
    void draw(wnk::ui::Ui &ui) override;
    void layout_content(wnk::ui::Ui &ui, const wnk::Rect &content) override;

 private:
    bool is_add_ = false;
    std::string name_, initials_;
    profiles::AvatarType avatar_type_ = profiles::AvatarType::Initials;
    int art_id_ = 1;
    int initials_color_ = 0;
    wnk::ui::ClickHandler on_click_;
    float size_;
    Badge badge_ = Badge::None;
    bool managing_ = false;
    bool current_ = false;
    wnk::ui::Tween grow_;
    float lift_t_ = 0.0f;
    float laid_out_scale_ = 1.0f;
    IconView *badge_icon_ = nullptr;
    IconView *plus_light_ = nullptr;
    IconView *plus_dark_ = nullptr;
    wnk::ui::View *delete_btn_ = nullptr;
    wnk::ui::View *edit_btn_ = nullptr;
    glass::Surface glass_surface_;
    glow::Effect glow_;
};

}  // namespace csweb::ui
