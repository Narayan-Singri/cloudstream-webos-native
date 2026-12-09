// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/profiles_screen.hpp"

#include "profiles/profiles.hpp"
#include "ui/screens/profile_edit_screen.hpp"
#include "ui/theme/theme.hpp"
#include "ui/widgets/hero_backdrop_service.hpp"
#include "ui/widgets/pill_button.hpp"
#include "ui/widgets/profile_avatar.hpp"

#include "wnk/log.hpp"

namespace csweb::ui {

using namespace wnk::ui;

namespace {
constexpr const char *kCat = "csweb";
}  // namespace

ProfilesScreen::ProfilesScreen(app::Services &s, bool startup, std::function<void(Ui &)> on_chosen)
    : Screen("Profiles"), s_(s), startup_(startup), on_chosen_(std::move(on_chosen)) {
    name = "profiles";

    // Full-screen pre-blurred current hero backdrop (shared with Home & Page 2).
    add<SharedBlurredBackdropView>();

    auto &col = add<Column>(34);
    col.set_width(Dim::fill()).set_height(Dim::fill());
    col.set_padding({theme::kSafeX, 150, theme::kSafeX, 80});
    col.set_align(Align::Center, Align::Start);

    auto &title = col.add<Label>("Who's watching?", TextRole::Title);
    title.set_font_size(56).set_bold(true);
    title.set_color(theme::Color::hex(0xFFFFFFFF));
    title.set_align(Align::Center, Align::Start);

    hint_ = &col.add<Label>("");
    hint_->set_color(theme::Color::hex(0xFFFFFFCC)).set_font_size(theme::kLabel);
    hint_->set_align(Align::Center, Align::Start);

    tiles_ = &col.add<wnk::ui::Row>(64);
    tiles_->set_align(Align::Center, Align::Start);
    tiles_->set_padding({0, 32, 0, 0});
    tiles_->set_focus_scope();

    auto &corner = add<wnk::ui::Row>(0);
    corner.set_align(Align::End, Align::End);
    corner.set_padding({0, 0, theme::kSafeX, 64});
    manage_ = &corner.add<PillButton>("Manage profiles", "settings", PillButton::Style::Glass, [this](Ui &ui) {
        managing_ = !managing_;
        rebuild();
        if (first_) ui.focus(first_);
    }, 60);
    manage_->set_frosted(true);
    manage_->set_glow_enabled(false);
    manage_->name = "profiles.manage";

    rebuild();
}

void ProfilesScreen::on_show(Ui &ui) {
    Screen::on_show(ui);
    rebuild();
    if (first_) ui.focus(first_);
}

bool ProfilesScreen::on_back(Ui &ui) {
    if (managing_) {
        managing_ = false;
        rebuild();
        if (first_) ui.focus(first_);
        return true;
    }
    if (startup_) {
        if (s_.ctx) s_.ctx->quit("back on profile selection");
        return true;
    }
    return false;
}

void ProfilesScreen::save() { s_.settings->set(settings::kProfiles, s_.profiles.to_json()); }

void ProfilesScreen::rebuild() {
    tiles_->clear_children();
    first_ = nullptr;
    hint_->set_text(managing_ ? "Choose pencil to edit or bin to delete a profile."
                              : "Each profile has its own library, home source and searches.");
    manage_->set_text(managing_ ? "Done" : "Manage profiles");
    manage_->set_icon(managing_ ? "check" : "settings");

    for (const auto &p : s_.profiles.all()) {
        const int key = p.key_index;
        auto &a = tiles_->add<ProfileAvatar>(
            p.name, profiles::initials(p.name), p.avatar_type, p.art_id, p.initials_color,
            [this, key](Ui &ui) { choose(ui, key); });
        a.set_badge(p.locked() ? ProfileAvatar::Badge::Lock : ProfileAvatar::Badge::None);
        a.set_current(!managing_ && key == s_.profiles.selected() && s_.profiles.all().size() > 1);
        a.set_manage_actions(
            managing_, [this, key](Ui &ui) { request_delete(ui, key); },
            [this, key](Ui &ui) { open_edit(ui, key); });
        a.name = "profiles.profile." + std::to_string(key);

        View *focus_target = managing_ ? a.edit_button() : static_cast<View *>(&a);
        if (focus_target != nullptr && (first_ == nullptr || key == s_.profiles.selected())) {
            first_ = focus_target;
        }
    }

    auto &add_tile = tiles_->add<ProfileAvatar>("Add", [this](Ui &ui) { open_create(ui); });
    add_tile.name = "profiles.add";
    add_tile.accessible_label = "Add profile";
    if (first_ == nullptr) first_ = &add_tile;
}

void ProfilesScreen::choose(Ui &ui, int key_index) {
    const profiles::Profile *p = s_.profiles.find(key_index);
    if (p == nullptr) return;
    auto enter = [this, key_index](Ui &u) {
        auto chosen = on_chosen_;
        const bool startup = startup_;
        s_.router->switch_profile(u, key_index);
        if (startup && chosen) chosen(u);
    };
    if (p->locked()) {
        open_pin_popup_verify(ui, s_, key_index, p->name, std::move(enter));
        return;
    }
    enter(ui);
}

void ProfilesScreen::open_create(Ui &ui) {
    s_.router->nav().push(ui, std::make_unique<ProfileEditScreen>(s_, -1));
}

void ProfilesScreen::open_edit(Ui &ui, int key_index) {
    const profiles::Profile *p = s_.profiles.find(key_index);
    if (p == nullptr) return;
    auto push_edit = [this, key_index](Ui &u) {
        s_.router->nav().push(u, std::make_unique<ProfileEditScreen>(s_, key_index));
    };
    if (p->locked()) {
        open_pin_popup_verify(ui, s_, key_index, p->name, std::move(push_edit));
        return;
    }
    push_edit(ui);
}

void ProfilesScreen::request_delete(Ui &ui, int key_index) {
    if (s_.profiles.all().size() <= 1) {
        ui.toast("Cannot delete the last remaining profile.");
        return;
    }
    const profiles::Profile *p = s_.profiles.find(key_index);
    if (p == nullptr) return;
    const std::string pname = p->name;

    auto ask_and_delete = [this, key_index, pname](Ui &u) {
        confirm_delete_profile(u, pname, [this, key_index](Ui &v) {
            if (s_.profiles.all().size() <= 1) {
                v.toast("Cannot delete the last remaining profile.");
                return;
            }
            if (s_.profiles.selected() == key_index) {
                int fallback_key = -1;
                for (const auto &cand : s_.profiles.all()) {
                    if (cand.key_index != key_index) {
                        fallback_key = cand.key_index;
                        break;
                    }
                }
                if (fallback_key >= 0) s_.router->switch_profile(v, fallback_key, false);
            }
            s_.profiles.remove(key_index);
            save();
            s_.settings->erase_profile(key_index);
            s_.library->erase_profile(key_index);
            s_.profile_changed.emit();
            WNK_LOGI(kCat, "profiles: deleted %d", key_index);
            rebuild();
            if (first_) v.focus(first_);
        });
    };

    if (p->locked()) {
        open_pin_popup_verify(ui, s_, key_index, pname, std::move(ask_and_delete));
        return;
    }
    ask_and_delete(ui);
}

}  // namespace csweb::ui
