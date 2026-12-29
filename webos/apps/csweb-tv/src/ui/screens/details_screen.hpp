// SPDX-License-Identifier: GPL-3.0-or-later
//
// Details (Apple TV style):
//   - Full-screen hero with decode-first A/B backdrop, source pill, logo/title, meta, plot,
//     date/duration, Play/Resume + Library dropdown ("+" / check) + Info button, "Starring …",
//     and peek of the first row.
//   - Single scroll progress p (0..1) cross-fades sharp -> pre-blurred SharedBackdrop, fades/lifts
//     hero text, and reveals a pinned small centered title at the top.
//   - TV/Anime order: Sub/Dub dropdown (if >1), Season tabs (if >1 season) OR Episode range dropdown
//     (if flat list >50), virtualised horizontal Episodes rail, Trailers, Cast & Crew, Related, About.
//   - Movie order: Cast & Crew, Trailers, Related, About (with CNC verse / NetMirror 1-ep fix).
#pragma once

#include "app/router.hpp"
#include "runtime/episode_groups.hpp"
#include "runtime/runtime_types.hpp"
#include "ui/widgets/edge_scroll_rail.hpp"

#include "wnk/ui/collection.hpp"
#include "wnk/ui/navigation.hpp"

#include <map>
#include <string>
#include <vector>

namespace csweb::ui {

class DetailsBackdropLayer;
class DetailsLibraryDropdown;
class DetailsOptionDropdown;
class DetailsTitleView;
class PillButton;

class DetailsScreen : public wnk::ui::Screen {
 public:
    DetailsScreen(app::Services &s, std::string provider, runtime::SearchResult item, bool resume = false);
    ~DetailsScreen() override;
    void on_show(wnk::ui::Ui &ui) override;
    void on_hide(wnk::ui::Ui &ui) override;

 protected:
    void layout_content(wnk::ui::Ui &ui, const wnk::Rect &content) override;
    void update(wnk::ui::Ui &ui, float dt) override;
    bool on_action(wnk::ui::Ui &ui, const wnk::input::ActionEvent &e) override;
    bool on_wheel(wnk::ui::Ui &ui, float notches) override;
    void on_descendant_focused(wnk::ui::Ui &ui, wnk::ui::View *child, wnk::ui::View *focused) override;

 private:
    void load(wnk::ui::Ui &ui);
    void show_summary(wnk::ui::Ui &ui);
    void show(wnk::ui::Ui &ui);
    void show_group(const runtime::EpisodeGroup &g, size_t focus_idx = 0);
    void play(wnk::ui::Ui &ui, const runtime::Episode *ep);
    void play_resume(wnk::ui::Ui &ui);
    void refresh_library();
    void open_library_dropdown(wnk::ui::Ui &ui);
    void open_dub_dropdown(wnk::ui::Ui &ui);
    void open_range_dropdown(wnk::ui::Ui &ui);
    void scroll_to_view(wnk::ui::View *v);
    void scroll_to_hero(wnk::ui::Ui &ui);
    void focus_first_section(wnk::ui::Ui &ui);
    bool any_dropdown_open() const;
    library::Show show_info() const;
    static library::EpisodeRef episode_ref(const runtime::Episode &ep);
    std::string season_label(int season) const;
    void rebuild_sections_order();

    app::Services &s_;
    std::string provider_;
    runtime::SearchResult item_;
    runtime::Details details_;
    bool is_movie_ = false;
    std::map<runtime::EpisodeGroup, std::vector<runtime::Episode>> groups_;
    std::vector<std::string> dubs_;
    std::vector<int> seasons_;
    runtime::EpisodeGroup group_;
    std::map<runtime::EpisodeGroup, size_t> remembered_ep_;
    runtime::RuntimeClient::RequestId request_ = 0;
    bool loaded_ = false;
    bool resume_on_load_ = false;

    DetailsBackdropLayer *backdrop_ = nullptr;
    wnk::ui::View *scroll_canvas_ = nullptr;
    wnk::ui::View *hero_box_ = nullptr;
    PillButton *source_pill_ = nullptr;
    DetailsTitleView *hero_title_ = nullptr;
    wnk::ui::Label *meta_ = nullptr;
    wnk::ui::Label *plot_ = nullptr;
    wnk::ui::Label *date_dur_ = nullptr;
    wnk::ui::Label *status_ = nullptr;
    wnk::ui::Label *starring_ = nullptr;
    PillButton *loading_ = nullptr;
    PillButton *retry_btn_ = nullptr;
    PillButton *play_ = nullptr;
    PillButton *resume_ = nullptr;
    PillButton *bookmark_ = nullptr;
    PillButton *info_btn_ = nullptr;

    // Sections container (vertical flow inside scroll_canvas_)
    class DetailsSectionsView;
    DetailsSectionsView *sections_ = nullptr;
    wnk::ui::Row *ep_controls_row_ = nullptr;
    PillButton *dub_pill_ = nullptr;
    PillButton *range_pill_ = nullptr;
    EdgeScrollRail *season_rail_ = nullptr;
    wnk::ui::Label *ep_title_ = nullptr;
    EdgeScrollRail *episodes_rail_ = nullptr;

    wnk::ui::Label *trailers_title_ = nullptr;
    EdgeScrollRail *trailers_rail_ = nullptr;

    wnk::ui::Label *cast_title_ = nullptr;
    EdgeScrollRail *cast_rail_ = nullptr;

    wnk::ui::Label *more_title_ = nullptr;
    EdgeScrollRail *more_rail_ = nullptr;

    wnk::ui::View *about_section_ = nullptr;

    // Shared MorphDropdowns
    DetailsLibraryDropdown *library_dropdown_ = nullptr;
    DetailsOptionDropdown *dub_dropdown_ = nullptr;
    DetailsOptionDropdown *range_dropdown_ = nullptr;

    // Vertical transform scroll state (single owner)
    float scroll_y_ = 0.0f;
    float scroll_target_ = 0.0f;
    float max_scroll_ = 0.0f;
    float scroll_p_ = 0.0f;

    core::Signal::Subscription library_sub_;
    core::Signal::Subscription plugins_sub_;
    bool waiting_plugins_ = false;
    bool runtime_retried_ = false;
    bool summary_shown_ = false;
    std::string tmdb_applied_key_;
    std::optional<size_t> pending_range_focus_;
    double load_start_ms_ = 0.0;
    wnk::async::Lifetime life_;
};

}  // namespace csweb::ui
