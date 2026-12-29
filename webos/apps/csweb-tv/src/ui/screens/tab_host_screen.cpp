// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/tab_host_screen.hpp"

#include "ui/screens/library_screen.hpp"
#include "ui/screens/settings_screen.hpp"
#include "ui/theme/search_tokens.hpp"
#include "ui/widgets/hero_backdrop_service.hpp"
#include "ui/widgets/top_bar.hpp"

#include "wnk/log.hpp"
#include "wnk/ui/ui.hpp"

#include <algorithm>

namespace csweb::ui {

using namespace wnk::ui;

namespace {

constexpr const char *kCat = "csweb";

TopBar *find_top_bar(View *root) {
    if (!root) return nullptr;
    for (const auto &c : root->children()) {
        if (auto *tb = dynamic_cast<TopBar *>(c.get())) return tb;
    }
    return nullptr;
}

}  // namespace

TabHostScreen::TabHostScreen(app::Services &s) : Screen("TabHost"), s_(s) {
    name = "tab_host";
    set_focus_scope(false, false);

    // Stationary blurred hero backdrop shared behind all four nav tabs.
    add<SharedBlurredBackdropView>();

    home_ = &add<HomeScreen>(s_);
    home_->set_visible(true);
    active_tab_ = app::Router::Tab::Home;
}

Screen *TabHostScreen::ensure_tab(app::Router::Tab tab) {
    switch (tab) {
        case app::Router::Tab::Home: return home_;
        case app::Router::Tab::Search:
            if (!search_) search_ = &add<SearchScreen>(s_, false);
            return search_;
        case app::Router::Tab::Library:
            if (!library_) library_ = &add<LibraryScreen>(s_);
            return library_;
        case app::Router::Tab::Settings:
            if (!settings_) settings_ = &add<SettingsScreen>(s_);
            return settings_;
    }
    return home_;
}

void TabHostScreen::apply_slide(Screen *s, float x, float alpha, bool show_top_bar) {
    if (!s) return;
    if (s == search_ && search_->content_layer()) {
        search_->content_layer()->set_translation({x, 0.0f});
        search_->content_layer()->set_opacity(alpha);
        if (auto *tb = search_->top_bar()) tb->set_visible(show_top_bar);
        return;
    }
    if (s == settings_) {
        auto *ss = static_cast<SettingsScreen *>(settings_);
        if (ss->content_layer()) {
            ss->content_layer()->set_translation({x, 0.0f});
            ss->content_layer()->set_opacity(alpha);
            if (auto *tb = ss->top_bar()) tb->set_visible(show_top_bar);
            return;
        }
    }
    s->set_translation({x, 0.0f});
    s->set_opacity(alpha);
    if (auto *tb = find_top_bar(s)) {
        tb->set_visible(show_top_bar);
        tb->set_translation({-x, 0.0f});
    }
}

void TabHostScreen::deactivate_tab(app::Router::Tab tab, Screen *s) {
    if (!s) return;
    apply_slide(s, 0.0f, 1.0f, true);
    s->set_visible(false);
    // Keep Home, Search, and Settings alive (preserves TopBar/ProfileButton and scroll/focus); unmount Library.
    if (tab == app::Router::Tab::Library && library_) {
        remove_child(library_);
        library_ = nullptr;
    }
}

void TabHostScreen::finish_transition(Ui &ui) {
    if (!transitioning_) return;
    transitioning_ = false;
    if (outgoing_ && outgoing_ != incoming_) {
        outgoing_->on_hide(ui);
        deactivate_tab(outgoing_tab_, outgoing_);
    }
    if (incoming_) {
        incoming_->set_enabled(true);
        apply_slide(incoming_, 0.0f, 1.0f, true);
    }
    if (search_ && active_tab_ == app::Router::Tab::Search) {
        search_->on_slide_settled(ui);
    }
    WNK_LOGI(kCat, "nav: transition settled tab=%d max_frame=%.1fms", static_cast<int>(active_tab_), max_frame_ms_);
    outgoing_ = nullptr;
    incoming_ = nullptr;
}

void TabHostScreen::switch_to(Ui &ui, app::Router::Tab tab, bool animate) {
    if (tab == active_tab_ && !transitioning_) return;
    if (tab == active_tab_ && transitioning_) return;

    const app::Router::Tab prev_tab = active_tab_;
    Screen *prev_screen = transitioning_ ? incoming_ : ensure_tab(prev_tab);
    const float prev_cur_x = prev_screen ? prev_screen->translation().x : 0.0f;

    // Never stack more than 2 pages: finalize any older outgoing tab immediately.
    if (transitioning_ && outgoing_ && outgoing_ != prev_screen) {
        outgoing_->on_hide(ui);
        deactivate_tab(outgoing_tab_, outgoing_);
        outgoing_ = nullptr;
    }

    Screen *next_screen = ensure_tab(tab);
    if (!next_screen) return;

    active_tab_ = tab;
    next_screen->set_visible(true);
    next_screen->set_enabled(true);

    if (!animate) {
        if (prev_screen && prev_screen != next_screen) {
            prev_screen->on_hide(ui);
            deactivate_tab(prev_tab, prev_screen);
        }
        apply_slide(next_screen, 0.0f, 1.0f, true);
        next_screen->on_show(ui);
        if (tab == app::Router::Tab::Search && search_) search_->focus_primary(ui);
        else if (tab == app::Router::Tab::Home && home_) ui.focus_within(home_);
        else ui.focus_within(next_screen);
        return;
    }

    const int dir = (static_cast<int>(tab) > static_cast<int>(prev_tab)) ? 1 : -1;
    reduced_motion_ = false;
    slide_dir_ = dir;
    outgoing_tab_ = prev_tab;
    outgoing_ = prev_screen;
    incoming_ = next_screen;
    trans_start_ms_ = ui.now_ms();
    trans_dur_ms_ = reduced_motion_ ? search_tokens::kTabTransitionReducedMs : search_tokens::kTabTransitionMs;
    max_frame_ms_ = 0.0f;
    out_start_x_ = prev_cur_x;
    in_start_x_ = reduced_motion_ ? 0.0f : static_cast<float>(dir) * search_tokens::kTabSlideDistance;
    transitioning_ = true;

    if (search_ && (next_screen == search_ || prev_screen == search_)) {
        search_->set_lightweight_slide(true);
    }

    if (outgoing_ && outgoing_ != incoming_) {
        outgoing_->set_enabled(false);  // outgoing page is inert during transition
        apply_slide(outgoing_, out_start_x_, 1.0f, false);
    }
    apply_slide(incoming_, in_start_x_, 0.0f, true);

    next_screen->on_show(ui);
    // Move focus to incoming page at the START of the transition so the remote never feels dead.
    if (tab == app::Router::Tab::Search && search_) search_->focus_primary(ui);
    else if (tab == app::Router::Tab::Home && home_) {
        if (!ui.focus_within(home_)) home_->focus_initial(ui);
    } else {
        ui.focus_within(next_screen);
    }

    WNK_LOGI(kCat, "nav: tab %d -> %d (dir=%d)", static_cast<int>(prev_tab), static_cast<int>(tab), dir);
}

void TabHostScreen::open_search(Ui &ui, const std::string &query) {
    switch_to(ui, app::Router::Tab::Search, false);
    if (search_) search_->start_query(ui, query);
}

void TabHostScreen::on_show(Ui &ui) {
    Screen::on_show(ui);
    if (Screen *cur = ensure_tab(active_tab_)) {
        cur->set_visible(true);
        cur->set_enabled(true);
        apply_slide(cur, 0.0f, 1.0f, true);
        cur->on_show(ui);
    }
}

void TabHostScreen::on_hide(Ui &ui) {
    finish_transition(ui);
    if (Screen *cur = ensure_tab(active_tab_)) cur->on_hide(ui);
    Screen::on_hide(ui);
}

bool TabHostScreen::on_back(Ui &ui) {
    if (transitioning_) finish_transition(ui);
    if (Screen *cur = ensure_tab(active_tab_)) {
        if (cur->on_back(ui)) return true;
    }
    if (active_tab_ != app::Router::Tab::Home) {
        switch_to(ui, app::Router::Tab::Home, true);
        return true;
    }
    return false;
}

void TabHostScreen::update(Ui &ui, float dt) {
    Screen::update(ui, dt);
    // Pre-warm SearchScreen shell off-screen once Home is idle so first Home->Search has zero mount stutter.
    if (!search_ && !transitioning_ && home_ && home_->is_ready()) {
        search_ = &add<SearchScreen>(s_, false);
        search_->set_visible(false);
        search_->set_lightweight_slide(true);
    }
    if (!transitioning_) return;
    max_frame_ms_ = std::max(max_frame_ms_, dt * 1000.0f);
    const double elapsed = ui.now_ms() - trans_start_ms_;
    const float raw = static_cast<float>(std::clamp(elapsed / std::max(1.0, trans_dur_ms_), 0.0, 1.0));
    const float k = reduced_motion_ ? raw : search_tokens::ease_tab_transition(raw);

    const float out_target_x = reduced_motion_ ? 0.0f : -static_cast<float>(slide_dir_) * search_tokens::kTabSlideDistance;
    if (outgoing_ && outgoing_ != incoming_) {
        const float ox = out_start_x_ + (out_target_x - out_start_x_) * k;
        apply_slide(outgoing_, ox, 1.0f - k, false);
    }
    if (incoming_) {
        const float ix = in_start_x_ * (1.0f - k);
        apply_slide(incoming_, ix, k, true);
    }
    if (raw >= 1.0f) finish_transition(ui);
}

}  // namespace csweb::ui
