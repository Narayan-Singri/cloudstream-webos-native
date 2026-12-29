// SPDX-License-Identifier: GPL-3.0-or-later
//
// Hosts the four top-level nav tabs (Home 0, Search 1, Library 2, Settings 3) above a single
// stationary SharedBlurredBackdropView, driving the state-aware macOS-style horizontal slide +
// opacity transition while keeping TopBar (nav pill, profile logo, source pill) fixed in place.
#pragma once

#include "app/router.hpp"
#include "ui/screens/home_screen.hpp"
#include "ui/screens/search_screen.hpp"

#include "wnk/ui/navigation.hpp"

#include <memory>

namespace csweb::ui {

class TabHostScreen : public wnk::ui::Screen {
 public:
    explicit TabHostScreen(app::Services &s);

    HomeScreen *home() const { return home_; }
    app::Router::Tab active_tab() const { return active_tab_; }

    void switch_to(wnk::ui::Ui &ui, app::Router::Tab tab, bool animate = true);
    void open_search(wnk::ui::Ui &ui, const std::string &query);

    void on_show(wnk::ui::Ui &ui) override;
    void on_hide(wnk::ui::Ui &ui) override;
    bool on_back(wnk::ui::Ui &ui) override;
    void update(wnk::ui::Ui &ui, float dt) override;

 private:
    wnk::ui::Screen *ensure_tab(app::Router::Tab tab);
    void apply_slide(wnk::ui::Screen *s, float x, float alpha, bool show_top_bar);
    void finish_transition(wnk::ui::Ui &ui);
    void deactivate_tab(app::Router::Tab tab, wnk::ui::Screen *s);

    app::Services &s_;
    app::Router::Tab active_tab_ = app::Router::Tab::Home;

    HomeScreen *home_ = nullptr;
    SearchScreen *search_ = nullptr;
    wnk::ui::Screen *library_ = nullptr;
    wnk::ui::Screen *settings_ = nullptr;

    // Active transition state (at most 2 tabs live simultaneously).
    bool transitioning_ = false;
    bool reduced_motion_ = false;
    int slide_dir_ = 1;
    double trans_start_ms_ = 0.0;
    double trans_dur_ms_ = 380.0;
    float max_frame_ms_ = 0.0f;
    float out_start_x_ = 0.0f;
    float in_start_x_ = 0.0f;
    app::Router::Tab outgoing_tab_ = app::Router::Tab::Home;
    wnk::ui::Screen *outgoing_ = nullptr;
    wnk::ui::Screen *incoming_ = nullptr;
};

}  // namespace csweb::ui
