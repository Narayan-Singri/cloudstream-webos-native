// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/widgets/top_bar.hpp"

#include "profiles/profiles.hpp"
#include "ui/theme/theme.hpp"
#include "ui/widgets/glow.hpp"
#include "ui/widgets/pill_button.hpp"
#include "ui/widgets/profile_avatar.hpp"

#include <algorithm>
#include <cstdio>

namespace csweb::ui {

using namespace wnk::ui;
using Tab = app::Router::Tab;

class ProfileButton : public View {
 public:
    explicit ProfileButton(ClickHandler on_click) : on_click_(std::move(on_click)) {
        set_focusable(true);
        set_focus_ring(false);
        name = "nav.profile";
        accessible_label = "Profiles";
        glow_.set_lift(4.0f);
        glow_.set_expand(3.0f);
        glow_.set_shadow_alpha(0.85f);
    }

    void set_profile(const std::string &profile_name, const std::string &initials, profiles::AvatarType avatar_type,
                     int art_id, int initials_color, wnk::render::Color colour) {
        profile_name_ = profile_name;
        initials_ = initials;
        avatar_type_ = avatar_type;
        art_id_ = art_id;
        initials_color_ = initials_color;
        colour_ = colour;
        glow_.set_palette(glow::tinted_palette(colour));
        accessible_label = profile_name_.empty() ? "Profiles" : profile_name_;
    }

    std::string accessible_text() const override { return accessible_label; }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size) override { return {72.0f, 72.0f}; }

    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (e.action != wnk::input::Action::Confirm || !on_click_) return false;
        if (e.phase == wnk::input::Phase::Press) on_click_(ui);
        return true;
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        const bool focused = ui.is_focused(this);
        glow_.update(*this, dt, focused);
        if (focused && (clock_text_.empty() || ui.now_ms() - last_clock_ms_ > 10000)) {
            last_clock_ms_ = ui.now_ms();
            const std::time_t now = std::time(nullptr);
            if (const std::tm *lt = std::localtime(&now)) clock_text_ = format_clock_12h(*lt);
        }
    }

    void draw(Ui &ui) override {
        auto &r = ui.renderer();
        const wnk::Rect f = frame();
        const float rad = f.h * 0.5f;
        glow_.draw_under(ui, f, rad);

        const wnk::Rect disc = glow_.expanded(f);
        draw_avatar_disc(ui, disc, avatar_type_, art_id_, initials_color_, initials_, 28.0f);
        glow_.draw_over(ui, f, rad);

        const float t = glow_.progress();
        if (t <= 0.001f) return;

        // Two-line block beside the right side of the logo, vertically centred, sliding/fading out on hover/focus:
        //   Line 1: time (bold white)
        //   Line 2: profile name (~1.15x bigger & bolder, left-aligned to the same x)
        const wnk::render::TextStyle cs{ui.theme().bold, 24.0f, ui.fade(theme::kText.with_alpha(t))};
        const wnk::render::TextStyle ns{ui.theme().bold, 28.0f, ui.fade(theme::kText.with_alpha(t))};
        const bool has_time = !clock_text_.empty();
        const bool has_name = !profile_name_.empty();
        if (!has_time && !has_name) return;

        const float ch = has_time ? r.line_height(cs) : 0.0f;
        const float nh = has_name ? r.line_height(ns) : 0.0f;
        const float gap = (has_time && has_name) ? 4.0f : 0.0f;
        const float total_h = ch + gap + nh;
        const float bx = disc.x + disc.w + 16.0f - (1.0f - t) * 10.0f;
        float by = disc.y + (disc.h - total_h) * 0.5f;

        if (has_time) {
            r.draw_text(cs, {bx, by + r.ascent(cs)}, clock_text_);
            by += ch + gap;
        }
        if (has_name) {
            r.draw_text(ns, {bx, by + r.ascent(ns)}, profile_name_);
        }
    }

 private:
    ClickHandler on_click_;
    std::string profile_name_;
    std::string initials_;
    profiles::AvatarType avatar_type_ = profiles::AvatarType::Initials;
    int art_id_ = 1;
    int initials_color_ = 0;
    std::string clock_text_;
    double last_clock_ms_ = -1e9;
    wnk::render::Color colour_ = theme::kPlaceholder;
    glow::Effect glow_;
};

TopBar::TopBar(app::Router &router, Tab current) : Row(0), router_(router) {
    set_padding({theme::kSafeX, theme::kSafeTop, theme::kSafeX, 0});
    set_align(Align::Stretch, Align::Start);

    auto &left = add<Row>(0);
    left.set_width(Dim::fill());
    left.set_align(Align::Start, Align::Center);
    profile_ = &left.add<ProfileButton>([&router](Ui &ui) { router.open_profiles(ui); });
    profile_sub_ = router.services().profile_changed.subscribe([this] { show_profile(); });
    show_profile();

    auto &nav = add<NavBar>();
    struct Item {
        const char *text, *icon;
        Tab tab;
    };
    const Item items[] = {{"Home", "", Tab::Home},
                          {"Search", "search", Tab::Search},
                          {"Library", "bookmark", Tab::Library},
                          {"Settings", "settings", Tab::Settings}};
    for (const auto &it : items) {
        const Tab tab = it.tab;
        auto &b = nav.add_tab(it.text, it.icon, [&router, tab](Ui &ui) { router.open_tab(ui, tab); });
        b.name = std::string("nav.") + it.text;
        if (tab == current) current_tab_ = &b;
    }
    nav.set_selected(static_cast<size_t>(current));

    right_ = &add<Row>(20);
    right_->set_width(Dim::fill());
    right_->set_justify(Align::End);
    right_->set_align(Align::Stretch, Align::Center);
}

namespace {
constexpr float kBackingBelow = 90;  // the strip reaches this far below the bar's controls, fading out
constexpr float kBackingFade = 120;  // scrolled this far, the strip is fully shown

glass::Style backing_style() {
    // The navigation pill's glass, as a full-width strip: no shadow and no border, its lower part
    // fading out so there is no hard line under the bar; composed at a quarter of the size.
    glass::Style s = glass::panel_style();
    s.tint_alpha = 0.62f;
    s.ground_alpha = 0.9f;
    s.shadow = false;
    s.border_top = s.border_bottom = 0;
    s.highlight = 0.04f;
    s.fade_bottom = 0.5f;
    s.resolution = 0.25f;
    return s;
}
}  // namespace

void TopBar::draw(Ui &ui) {
    if (scroller_ == nullptr) return;
    const float shown = std::clamp(scroller_->scroll_offset().y / kBackingFade, 0.0f, 1.0f);
    if (shown <= 0) return;
    const wnk::Rect f = frame();
    // A little wider than the screen so the side borders fall outside it.
    backing_.draw(ui, {f.x - 2, f.y - 2, f.w + 4, f.h + kBackingBelow + 2}, 0, backing_style(), shown, {},
                  glass::scroll_shift(*this));
}

void TopBar::show_profile() {
    const auto &s = router_.services();
    const profiles::Profile &p = s.profiles.current();
    profile_->set_profile(p.name, profiles::initials(p.name), p.avatar_type, p.art_id, p.initials_color,
                          theme::avatar_colour(p.initials_color));
}

}  // namespace csweb::ui
