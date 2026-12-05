// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/app_icon_screen.hpp"

#include "settings/preferences.hpp"
#include "ui/theme/theme.hpp"
#include "ui/widgets/glow.hpp"
#include "ui/widgets/icons.hpp"
#include "ui/widgets/pill_button.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace csweb::ui {

using namespace wnk::ui;

namespace {
struct IconOption {
    const char *id;
    const char *label;
    const char *asset;
};

constexpr std::array<IconOption, 3> kOptions{{
    {"interstellar", "Interstellar", "brand/icon_interstellar.png"},
    {"fog", "Fog", "brand/icon_fog.png"},
    {"smoke", "Smoke", "brand/icon_smoke.png"},
}};

constexpr float kTileBase = 210.0f;
constexpr float kTileGrow = 1.13f;
constexpr float kNameGap = 24.0f;
constexpr float kNameH = 44.0f;

class AppIconTile : public View {
 public:
    AppIconTile(const IconOption &opt, bool selected, std::function<void(Ui &)> on_click)
        : label_(opt.label), selected_(selected), on_click_(std::move(on_click)) {
        set_focusable(true);
        set_focus_ring(false);
        accessible_label = opt.label;
        image_ = &add<ImageView>(asset_url(opt.asset));
        image_->set_fit(ImageFit::Cover);
        image_->set_background(theme::Color::hex(0x000000FF), 38.0f);
        check_icon_ = &add<IconView>(icon_url("check", true));
        check_icon_->set_visible(selected_);
        depth_.set_lift(4.0f);
        depth_.set_expand(0.0f);
        depth_.set_shadow_alpha(1.0f);
    }

    void set_selected(bool on) {
        selected_ = on;
        if (check_icon_) check_icon_->set_visible(on);
    }

    std::string accessible_text() const override {
        return selected_ ? label_ + ", selected" : label_;
    }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size) override {
        return {kTileBase * kTileGrow + 24.0f, kTileBase * kTileGrow + kNameGap + kNameH};
    }

    void layout_content(Ui &ui, const wnk::Rect &c) override {
        last_content_ = c;
        has_content_ = true;
        apply_geometry(ui);
    }

    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (e.action != wnk::input::Action::Confirm || !on_click_) return false;
        if (e.phase == wnk::input::Phase::Press) on_click_(ui);
        return true;
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        depth_.update(*this, dt, ui.is_focused(this));
        const float t = depth_.progress();
        if (has_content_ && std::fabs(t - last_t_) > 0.0001f) {
            last_t_ = t;
            apply_geometry(ui);
        }
    }

    void draw(Ui &ui) override {
        depth_.draw_under(ui, image_->frame(), 38.0f);
    }

    void draw_over(Ui &ui) override {
        auto &r = ui.renderer();
        const float t = depth_.progress();
        const wnk::Rect img = image_->frame();

        // Superscript green checkmark badge on the selected icon.
        if (selected_) {
            const float b = 42.0f;
            const float bx = img.right() - b * 0.62f;
            const float by = img.y - b * 0.38f;
            r.fill_rect({bx - 3.0f, by - 3.0f, b + 6.0f, b + 6.0f}, ui.fade(theme::kBackground), (b + 6.0f) * 0.5f);
            r.fill_rect({bx, by, b, b}, ui.fade(theme::kOk), b * 0.5f);
        }

        // Animated icon name below the tile: slides up and brightens smoothly on focus.
        const bool focused = ui.is_focused(this);
        const float alpha = 0.55f + 0.45f * t;
        const float font_sz = 26.0f + 4.0f * t;
        const wnk::render::TextStyle ns{ui.theme().bold, font_sz,
                                       ui.fade((focused ? theme::kText : theme::kTextSecondary).with_alpha(alpha))};
        const float nw = r.measure_text(ns, label_);
        const float ny = img.bottom() + kNameGap - 4.0f * t;
        r.draw_text(ns, {frame().x + (frame().w - nw) * 0.5f, ny + r.ascent(ns)}, label_);
    }

 private:
    void apply_geometry(Ui &ui) {
        const float t = depth_.progress();
        const float s = 1.0f + (kTileGrow - 1.0f) * t;
        const float d = kTileBase * s;
        const float cx = last_content_.x + last_content_.w * 0.5f;
        const float cy = last_content_.y + kTileBase * kTileGrow * 0.5f;
        const wnk::Rect img{cx - d * 0.5f, cy - d * 0.5f, d, d};
        image_->layout(ui, img);
        if (check_icon_) {
            const float b = 42.0f;
            const float bx = img.right() - b * 0.62f;
            const float by = img.y - b * 0.38f;
            check_icon_->layout(ui, {bx + b * 0.22f, by + b * 0.22f, b * 0.56f, b * 0.56f});
        }
    }

    std::string label_;
    bool selected_ = false;
    std::function<void(Ui &)> on_click_;
    ImageView *image_ = nullptr;
    IconView *check_icon_ = nullptr;
    wnk::Rect last_content_{};
    bool has_content_ = false;
    float last_t_ = -1.0f;
    glow::Effect depth_;
};
}  // namespace

AppIconScreen::AppIconScreen(app::Services &s) : Screen("Change App Icon"), s_(s) {
    name = "app_icons";
    set_background(theme::kBackground);

    const std::string cur = s_.settings->get_string(settings::kAppIcon, "smoke");
    for (int i = 0; i < static_cast<int>(kOptions.size()); ++i) {
        if (cur == kOptions[static_cast<size_t>(i)].id) selected_index_ = i;
    }

    auto &root = add<Column>(28);
    root.set_width(Dim::fill()).set_height(Dim::fill());
    root.set_padding({theme::kSafeX, 140, theme::kSafeX, 80});
    root.set_align(Align::Center, Align::Start);

    auto &title = root.add<Label>("Change App Icon", TextRole::Title);
    title.set_font_size(54).set_bold(true);
    title.set_align(Align::Center, Align::Start);

    auto &sub = root.add<Label>("Select an icon style for CloudStream.");
    sub.set_color(theme::kTextMuted).set_font_size(theme::kLabel);
    sub.set_align(Align::Center, Align::Start);

    auto &carousel = root.add<wnk::ui::Row>(44);
    carousel.set_align(Align::Center, Align::Center);
    carousel.set_padding({0, 64, 0, 0});
    carousel.set_focus_scope();

    auto &prev = carousel.add<PillButton>("<", "", PillButton::Style::Glass, [this](Ui &ui) { move_focus(ui, -1); }, 64);
    prev.name = "app_icons.prev";
    prev.accessible_label = "Previous icon";

    auto &list = carousel.add<wnk::ui::Row>(52);
    list.set_align(Align::Center, Align::Center);
    for (int i = 0; i < static_cast<int>(kOptions.size()); ++i) {
        auto &tile = list.add<AppIconTile>(kOptions[static_cast<size_t>(i)], i == selected_index_,
                                           [this, i](Ui &ui) { select_icon(ui, i); });
        tile.name = std::string("app_icons.") + kOptions[static_cast<size_t>(i)].id;
        tiles_.push_back(&tile);
    }

    auto &next = carousel.add<PillButton>(">", "", PillButton::Style::Glass, [this](Ui &ui) { move_focus(ui, 1); }, 64);
    next.name = "app_icons.next";
    next.accessible_label = "Next icon";

    auto &note = root.add<Label>(
        "Note: webOS caches the home drawer icon at install time; Smoke is packaged as the default launcher icon.",
        TextRole::Small);
    note.set_color(theme::kTextMuted).set_padding({0, 48, 0, 0});
    note.set_align(Align::Center, Align::Start);
}

void AppIconScreen::on_show(Ui &ui) {
    Screen::on_show(ui);
    if (selected_index_ >= 0 && selected_index_ < static_cast<int>(tiles_.size())) {
        ui.focus(tiles_[static_cast<size_t>(selected_index_)]);
    }
}

void AppIconScreen::select_icon(Ui &ui, int index) {
    if (index < 0 || index >= static_cast<int>(kOptions.size())) return;
    selected_index_ = index;
    for (int i = 0; i < static_cast<int>(tiles_.size()); ++i) {
        static_cast<AppIconTile *>(tiles_[static_cast<size_t>(i)])->set_selected(i == selected_index_);
    }
    const auto &opt = kOptions[static_cast<size_t>(selected_index_)];
    s_.settings->set(settings::kAppIcon, std::string(opt.id));
    ui.toast(std::string("App icon set to ") + opt.label + ".");
}

void AppIconScreen::move_focus(Ui &ui, int delta) {
    const int n = static_cast<int>(tiles_.size());
    if (n <= 0) return;
    int cur = selected_index_;
    for (int i = 0; i < n; ++i) {
        if (ui.is_focused(tiles_[static_cast<size_t>(i)])) {
            cur = i;
            break;
        }
    }
    const int next = std::clamp(cur + delta, 0, n - 1);
    ui.focus(tiles_[static_cast<size_t>(next)]);
}

}  // namespace csweb::ui
