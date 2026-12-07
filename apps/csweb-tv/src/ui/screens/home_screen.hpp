// SPDX-License-Identifier: GPL-3.0-or-later
//
// Home (Apple TV Silo-style redesign), preserving CloudStream's HomeFragment/HomeViewModel logic:
//   - full-screen 16:9 hero backdrop fixed behind the page, cross-fading to a pre-blurred copy as
//     scroll progress p goes 0 -> 1;
//   - bottom-left hero block (title, meta, 2-3 line plot, optional tagline, white "Details" pill +
//     next-hero frosted circle) and bottom-center carousel pagination dots aligned with the buttons;
//   - first row ("Continue Watching", or next non-empty row) peeks into the bottom of the screen;
//   - double-blur band directly beneath the unmodified TopBar/NavBar;
//   - 5-minute auto-advance timer (paused when scrolled/backgrounded), prev/current/next prefetching,
//     and Magic Remote pointer edge-zone navigation with dwell + lock.
#pragma once

#include "app/router.hpp"
#include "runtime/runtime_types.hpp"

#include "wnk/ui/collection.hpp"
#include "wnk/ui/navigation.hpp"

#include <deque>
#include <memory>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

namespace csweb::ui {

class EdgeHintOverlay;
class HeaderBlurBand;
class HeroBackdropLayer;
class HeroDots;
class PillButton;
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
    void update(wnk::ui::Ui &ui, float dt) override;

 private:
    struct Row {
        std::string name;
        bool horizontal = false;
        std::vector<runtime::SearchResult> items;
        wnk::ui::Label *title = nullptr;
        wnk::ui::CollectionView *rail = nullptr;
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
    wnk::ui::View *first_row_rail() const;

    app::Services &s_;
    std::string provider_;
    std::vector<std::unique_ptr<Row>> rows_;
    std::deque<PendingSection> pending_;
    std::vector<runtime::RuntimeClient::RequestId> requests_;
    std::vector<runtime::SearchResult> hero_pool_;
    std::unordered_map<std::string, runtime::Details> hero_details_cache_;
    std::unordered_map<std::string, uint64_t> hero_img_tickets_;
    size_t hero_index_ = 0;
    double hero_idle_ms_ = 0.0;
    bool hero_set_ = false;
    bool hero_done_ = false;
    bool hero_ready_ = false;
    bool loading_ = false;
    bool ready_ = false;
    bool hero_img_logged_ = false;
    float scroll_p_ = 0.0f;  // normalized 0..1 scroll-to-blur progress

    // Info-block cross-fade state on carousel switch
    bool info_fading_ = false;
    float info_fade_t_ = 1.0f;
    bool info_swapped_ = false;
    runtime::Details pending_hero_details_;

    // Pointer edge-zone navigation state
    int edge_side_ = 0;           // -1 left, +1 right, 0 none
    double edge_dwell_ms_ = 0.0;
    double edge_lock_until_ms_ = 0.0;
    bool edge_needs_rearm_ = false;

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
    wnk::ui::Column *content_ = nullptr;
    wnk::ui::Column *hero_ = nullptr;
    wnk::ui::Label *hero_title_ = nullptr, *hero_meta_ = nullptr, *hero_plot_ = nullptr, *hero_tagline_ = nullptr;
    PillButton *hero_play_ = nullptr, *hero_next_ = nullptr;
    HeroDots *hero_dots_ = nullptr;
    runtime::SearchResult hero_item_;
    wnk::ui::Column *state_ = nullptr;
    wnk::ui::Label *state_text_ = nullptr;
    PillButton *state_button_ = nullptr;
    StateAction state_action_ = StateAction::None;
    wnk::ui::Column *rows_box_ = nullptr;
    wnk::ui::Row *resume_title_ = nullptr;
    wnk::ui::CollectionView *resume_rail_ = nullptr;
    wnk::ui::Label *because_title_ = nullptr;
    wnk::ui::CollectionView *because_rail_ = nullptr;
    std::vector<runtime::SearchResult> because_items_;
    std::string because_provider_, because_key_;
    bool because_loading_ = false;
    std::vector<library::Resume> resume_;
    core::Signal::Subscription library_sub_;
    core::Signal::Subscription profile_sub_;
    core::Signal::Subscription plugins_sub_;
    wnk::async::Lifetime life_;
};

}  // namespace csweb::ui
