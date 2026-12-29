// SPDX-License-Identifier: GPL-3.0-or-later
//
// Home (Apple TV Silo-style redesign), preserving CloudStream's HomeFragment/HomeViewModel logic.
#pragma once

#include "app/router.hpp"
#include "runtime/runtime_types.hpp"

#include "wnk/ui/collection.hpp"
#include "wnk/ui/navigation.hpp"

#include <deque>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "ui/widgets/edge_scroll_rail.hpp"

namespace csweb::ui {

class EdgeHintOverlay;
class GoUpButton;
class HeaderBlurBand;
class HeroBackdropLayer;
class HeroDots;
using HomeRail = EdgeScrollRail;
class PillButton;
class RowHeader;
class SourceDropdown;
class TopBar;

class HomeScreen : public wnk::ui::Screen {
 public:
    explicit HomeScreen(app::Services &s);
    ~HomeScreen() override;
    void on_show(wnk::ui::Ui &ui) override;
    void on_hide(wnk::ui::Ui &ui) override;
    bool is_ready() const;
    void focus_initial(wnk::ui::Ui &ui);

 protected:
    bool on_action(wnk::ui::Ui &ui, const wnk::input::ActionEvent &e) override;
    bool on_wheel(wnk::ui::Ui &ui, float notches) override;
    void update(wnk::ui::Ui &ui, float dt) override;

 private:
    struct Row {
        std::string name;
        bool horizontal = false;
        bool is_top10 = false;
        std::vector<runtime::SearchResult> items;
        RowHeader *header = nullptr;
        HomeRail *rail = nullptr;
    };
    struct PendingSection {
        int index;
        double not_before_ms;
    };

    void refresh(wnk::ui::Ui &ui);
    std::string chosen_provider() const;
    std::string random_provider() const;
    void load(wnk::ui::Ui &ui, const std::string &provider);
    void request_section(wnk::ui::Ui &ui, int index);
    Row &row_for(const std::string &name, bool horizontal);
    void rebuild_row(Row &row);
    void pick_hero();
    void load_hero_at(size_t index);
    void advance_hero(int delta);
    void prefetch_neighbors();
    void show_hero(const runtime::Details &d, bool animate_crossfade);
    void apply_hero_details(const runtime::Details &d);
    void set_banner(bool shown);
    void show_skeleton(bool shown);
    void maybe_finish_loading();
    void open_provider_picker(wnk::ui::Ui &ui);
    enum class StateAction { None, Extensions, ChooseSource };
    void set_state_text(const std::string &text, StateAction action);
    void cancel_requests();
    void rebuild_resume();
    void update_because();
    void sync_dots_header();
    std::vector<HomeRail *> visible_rails() const;
    bool step_row(wnk::ui::Ui &ui, int delta);
    void scroll_back_to_top(wnk::ui::Ui &ui);

    app::Services &s_;
    std::string provider_;
    std::vector<std::unique_ptr<Row>> rows_;
    std::deque<PendingSection> pending_;
    std::vector<runtime::RuntimeClient::RequestId> requests_;
    std::vector<runtime::SearchResult> hero_pool_;
    std::unordered_map<std::string, runtime::Details> hero_details_cache_;
    std::set<std::string> tmdb_hero_done_;
    uint64_t hero_req_token_ = 0;
    int last_profile_key_ = -1;
    size_t hero_index_ = 0;
    double hero_idle_ms_ = 0.0;
    bool preloaded_next_ = false;
    int slide_dir_ = 1;
    uint64_t hero_logo_token_ = 0;
    wnk::image::ImageTicket hero_logo_ticket_ = 0;
    std::string hero_logo_url_;
    bool hero_set_ = false;
    bool hero_done_ = false;
    bool hero_ready_ = false;
    bool loading_ = false;
    bool ready_ = false;
    bool hero_img_logged_ = false;
    bool was_p_zero_ = true;
    float scroll_p_ = 0.0f;

    float wheel_accum_ = 0.0f;
    double last_wheel_step_ms_ = 0.0;

    bool info_fading_ = false;
    float info_fade_t_ = 1.0f;
    bool info_swapped_ = false;
    runtime::Details pending_hero_details_;

    int edge_side_ = 0;
    double edge_dwell_ms_ = 0.0;
    double edge_lock_until_ms_ = 0.0;

    mutable std::mt19937 rng_{std::random_device{}()};

    HeroBackdropLayer *backdrop_ = nullptr;
    wnk::ui::ScrollView *scroll_ = nullptr;
    wnk::ui::View *hero_spacer_ = nullptr;
    wnk::ui::View *skeleton_ = nullptr;
    HeaderBlurBand *header_blur_ = nullptr;
    EdgeHintOverlay *edge_hint_ = nullptr;
    TopBar *top_ = nullptr;
    bool shown_ = false;
    double requested_ms_ = 0;
    bool first_row_logged_ = false;
    PillButton *provider_button_ = nullptr;
    SourceDropdown *source_dropdown_ = nullptr;
    float last_source_window_h_ = 0.0f;
    wnk::ui::Column *content_ = nullptr;
    wnk::ui::Column *hero_ = nullptr;
    wnk::ui::Label *hero_title_ = nullptr, *hero_meta_ = nullptr, *hero_plot_ = nullptr, *hero_tagline_ = nullptr;
    wnk::ui::ImageView *hero_logo_ = nullptr;
    PillButton *hero_play_ = nullptr, *hero_next_ = nullptr;
    std::unique_ptr<HeroDots> hero_dots_owned_;
    HeroDots *hero_dots_ = nullptr;
    runtime::SearchResult hero_item_;
    wnk::ui::Column *state_ = nullptr;
    wnk::ui::Label *state_text_ = nullptr;
    PillButton *state_button_ = nullptr;
    StateAction state_action_ = StateAction::None;
    wnk::ui::Column *rows_box_ = nullptr;
    RowHeader *resume_header_ = nullptr;
    HomeRail *resume_rail_ = nullptr;
    RowHeader *because_header_ = nullptr;
    HomeRail *because_rail_ = nullptr;
    GoUpButton *go_up_ = nullptr;
    std::vector<runtime::SearchResult> because_items_;
    std::string because_provider_, because_key_;
    bool because_loading_ = false;
    std::vector<library::Resume> resume_;
    core::Signal::Subscription library_sub_;
    core::Signal::Subscription profile_sub_;
    core::Signal::Subscription plugins_sub_;
    std::shared_ptr<float> top10_dark_t_ = std::make_shared<float>(0.0f);
    bool top10_light_bg_ = false;
    wnk::async::Lifetime life_;
};

}  // namespace csweb::ui
