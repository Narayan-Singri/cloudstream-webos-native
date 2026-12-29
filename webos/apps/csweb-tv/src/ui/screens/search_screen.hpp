// SPDX-License-Identifier: GPL-3.0-or-later
//
// Search (Frosted Glass redesign):
//   - Top row: full-width frosted SearchBar (left TextField, clear "×", right inner Search pill
//     turning #0070C4 sky blue on hover/focus/non-empty) + circular Filter button.
//   - Main panel: 40px squircle frosted panel with internal scroll, per-profile Recent searches
//     (dustbin clear-all aligned with row "×" column, pencil edit, "×" delete) and
//     Recommendations (prefix-filtered recents + deduplicated suggestions, shimmer >300ms).
//   - Results view replaces the panel on search; Back returns to bar+panel keeping the query.
#pragma once

#include "app/router.hpp"
#include "runtime/runtime_types.hpp"
#include "search/suggestions.hpp"
#include "ui/widgets/edge_scroll_rail.hpp"

#include "wnk/async/async.hpp"
#include "wnk/ui/collection.hpp"
#include "wnk/ui/navigation.hpp"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace csweb::ui {

class PillButton;
class EdgeScrollRail;
class FilterDropdown;
class TopBar;

class SearchScreen : public wnk::ui::Screen {
 public:
    explicit SearchScreen(app::Services &s, bool standalone = true);
    ~SearchScreen() override;

    void on_show(wnk::ui::Ui &ui) override;
    void on_hide(wnk::ui::Ui &ui) override;
    void update(wnk::ui::Ui &ui, float dt) override;
    bool on_back(wnk::ui::Ui &ui) override;
    bool on_action(wnk::ui::Ui &ui, const wnk::input::ActionEvent &e) override;

    void start_query(wnk::ui::Ui &ui, const std::string &query);

    // Used by TabHostScreen so TopBar & SharedBlurredBackdrop stay fixed while content slides.
    wnk::ui::View *content_layer() const { return content_layer_; }
    TopBar *top_bar() const { return top_bar_; }
    void focus_primary(wnk::ui::Ui &ui);
    void set_lightweight_slide(bool on);
    void on_slide_settled(wnk::ui::Ui &ui);

 private:
    struct Group {
        std::string provider;
        std::vector<runtime::SearchResult> items;
        wnk::ui::Label *title = nullptr;
        EdgeScrollRail *rail = nullptr;
    };

    void search(wnk::ui::Ui &ui, const std::string &raw);
    void text_changed(wnk::ui::Ui &ui, const std::string &text);
    void fetch_suggestions(wnk::ui::Ui &ui, const std::string &text);
    void rebuild_panel();
    void clear_suggestions();
    void clear_history(wnk::ui::Ui &ui);
    void delete_history_item(wnk::ui::Ui &ui, const std::string &item, size_t row_index);
    std::vector<std::string> load_history() const;
    void save_history_query(const std::string &q);
    void open_filter_popup(wnk::ui::Ui &ui);
    void refresh_filter_badge();
    void update_status();
    void cancel();
    void show_results_mode(bool on);

    app::Services &s_;
    bool standalone_ = true;

    wnk::ui::View *content_layer_ = nullptr;
    TopBar *top_bar_ = nullptr;
    wnk::ui::View *search_bar_ = nullptr;
    wnk::ui::TextField *field_ = nullptr;
    wnk::ui::View *clear_text_btn_ = nullptr;
    wnk::ui::View *search_pill_ = nullptr;
    wnk::ui::View *filter_btn_ = nullptr;
    FilterDropdown *filter_dropdown_ = nullptr;

    wnk::ui::View *panel_box_ = nullptr;
    wnk::ui::ScrollView *panel_scroll_ = nullptr;
    wnk::ui::Column *panel_content_ = nullptr;
    wnk::ui::View *first_panel_focus_ = nullptr;

    wnk::ui::ScrollView *results_scroll_ = nullptr;
    wnk::ui::Column *results_ = nullptr;
    wnk::ui::Label *status_ = nullptr;

    core::Signal::Subscription plugins_sub_;
    core::Signal::Subscription profile_sub_;

    size_t asked_ = 0;
    size_t skipped_ = 0;
    std::vector<std::unique_ptr<Group>> groups_;
    std::map<runtime::RuntimeClient::RequestId, std::string> running_;
    std::vector<std::pair<std::string, std::string>> failed_;
    std::string query_;
    bool shown_ = false;
    bool lightweight_slide_ = false;
    bool panel_dirty_ = false;
    bool defer_focus_field_ = false;

    // Suggestions state
    double suggest_due_ms_ = 0.0;
    double suggest_started_ms_ = 0.0;
    bool suggest_loading_ = false;
    bool suggest_error_ = false;
    std::string suggest_text_;
    std::vector<std::string> suggest_titles_;
    uint64_t suggest_token_ = 0;
    search::SuggestionCache suggest_cache_;
    wnk::async::CancellationSource suggest_cancel_;

    wnk::async::Lifetime life_;
};

}  // namespace csweb::ui
