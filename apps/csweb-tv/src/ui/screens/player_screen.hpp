// SPDX-License-Identifier: GPL-3.0-or-later
//
// The player (Apple-glass monochrome TV redesign), preserving CloudStream's GeneratorPlayer logic:
//   - loads links (loadLinks), auto-skips or lets user skip loading, plays best link with mirror fallback;
//   - torrent & proxy resolution, resume/save position, autoplay next episode, subtitle auto-select & sync;
//   - redesigned frosted-glass HUD: top-left floating icons, center Play/Pause + frosted ±Ns spirals
//     (replaced by FrostedSpinner while loading/buffering), title/series block with Skip Intro & Next Episode
//     fill-sweep pills, floating frosted timeline pill with staged scrubbing & total/remaining toggle,
//     bottom frosted button groups, and slide-in Episode Sidebar.
#pragma once

#include "app/router.hpp"
#include "player/link_priority.hpp"
#include "player/media_factory.hpp"
#include "player/subtitle_file.hpp"
#include "settings/proxy_rules.hpp"
#include "runtime/runtime_types.hpp"
#include "ui/widgets/player_widgets.hpp"
#include "ui/widgets/quality_badge.hpp"

#include "wnk/app/wake_lock.hpp"
#include "wnk/media/controller.hpp"
#include "wnk/media/subtitle_view.hpp"
#include "wnk/ui/anim.hpp"
#include "wnk/ui/navigation.hpp"

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace csweb::ui {

class PillButton;
class SeekBar;

class PlayerScreen : public wnk::ui::Screen {
 public:
    PlayerScreen(app::Services &s, app::PlayTarget target);
    ~PlayerScreen() override;

    void on_show(wnk::ui::Ui &ui) override;
    void on_hide(wnk::ui::Ui &ui) override;
    bool on_back(wnk::ui::Ui &ui) override;

    // The app went to the background / came back (Application::on_lifecycle).
    void pause_for_background();
    void return_from_background();

 protected:
    bool on_action(wnk::ui::Ui &ui, const wnk::input::ActionEvent &e) override;
    void update(wnk::ui::Ui &ui, float dt) override;

 private:
    enum class AspectMode { Original, Fill };

    void load_links();
    void try_youtube_trailer_fallback(const std::string &yt_id, size_t instance_idx = 0);
    void links_changed();
    void start_best(wnk::ui::Ui &ui);
    void play_link(wnk::ui::Ui &ui, size_t index);
    void start_link(wnk::ui::Ui &ui, runtime::Link link);
    void begin_torrent(wnk::ui::Ui &ui, size_t index);
    settings::ProxyRule proxy_rule(const runtime::Link &link) const;
    void open_link(wnk::ui::Ui &ui, runtime::Link link, const std::string &proxy, const std::string &country);
    void poll_torrent(wnk::ui::Ui &ui);
    void next_mirror(wnk::ui::Ui &ui);
    void no_links(const std::string &why, bool link_hints = true);
    void stop_playback();
    void show_controls(bool reset_focus = false);
    void hide_controls(wnk::ui::Ui &ui);
    void toggle_aspect_mode();
    void apply_aspect_mode(AspectMode mode);
    void open_sources(wnk::ui::Ui &ui);
    void open_subtitles(wnk::ui::Ui &ui);
    void open_audio(wnk::ui::Ui &ui);
    void select_external_subtitle(wnk::ui::Ui &ui, size_t index);
    void auto_select_subtitles();
    void auto_select_audio();
    void open_subtitle_delay(wnk::ui::Ui &ui);
    int64_t seek_us(bool controls_hidden) const;
    int seek_seconds(bool controls_hidden) const;
    void trigger_skip(wnk::ui::Ui &ui, bool forward, bool show_feedback);
    void save_position();
    void play_next(wnk::ui::Ui &ui);
    void play_episode(wnk::ui::Ui &ui, size_t index);
    void open_episodes(wnk::ui::Ui &ui);
    void update_right_buttons_visibility();
    std::string link_label(const runtime::Link &l) const;
    player::LinkPreferences link_preferences() const;
    void populate_quality_badges(const runtime::Link &link, const wnk::media::PlaybackSnapshot *snap = nullptr);

    app::Services &s_;
    app::PlayTarget target_;
    std::vector<runtime::Link> links_;
    std::vector<runtime::Subtitle> subtitles_;
    std::set<size_t> errored_;
    std::set<std::string> errored_urls_;
    std::map<std::string, int> host_failures_;
    std::map<std::string, double> host_cooldown_until_ms_;
    runtime::RuntimeClient::RequestId request_ = 0;
    bool loading_ = true;
    bool started_ = false;
    size_t current_ = SIZE_MAX;
    std::string load_error_;

    std::unique_ptr<wnk::media::PlaybackController> controller_;
    std::vector<wnk::media::TrackInfo> tracks_;
    int external_sub_ = -1;
    std::vector<std::shared_ptr<const wnk::media::SubtitleCue>> external_cues_;
    int64_t sub_delay_us_ = 0;
    bool subs_auto_done_ = false;
    int64_t position_us_ = wnk::media::kNoTime;
    bool resume_on_return_ = false;
    bool next_pending_ = false;
    bool retry_pending_ = false;
    static constexpr int kMaxProxyRetries = 4;
    std::string proxy_in_use_;
    std::string proxy_country_;
    size_t proxy_retry_index_ = static_cast<size_t>(-1);
    int proxy_retries_ = 0;
    wnk::async::CancellationSource proxy_cancel_;
    bool held_pending_ = false;
    bool ended_pending_ = false;
    bool resumed_ = false;
    int64_t pending_seek_us_ = -1;
    int64_t last_good_position_us_ = -1;
    bool pending_was_paused_ = false;
    bool was_busy_ = false;
    double last_save_ms_ = 0;
    double link_open_ms_ = 0;
    int64_t duration_us_ = wnk::media::kNoTime;
    wnk::app::WakeLock screen_on_;

    // Intro segment (populated when provider supplies intro timestamps; -1 = none)
    int64_t intro_start_us_ = -1;
    int64_t intro_end_us_ = -1;
    bool show_remaining_ = false;
    AspectMode aspect_mode_ = AspectMode::Original;
    int stream_w_ = 0, stream_h_ = 0;

    // Inline link-loading state (centered spinner + Skip loading pill inside the player)
    wnk::ui::Column *skip_box_ = nullptr;
    wnk::ui::Label *loading_text_ = nullptr;
    PillButton *skip_ = nullptr;
    wnk::ui::Label *skip_caption_ = nullptr;

    // Subtitles & shared frost scrim
    wnk::media::SubtitleView *subs_view_ = nullptr;
    wnk::ui::View *shared_scrim_ = nullptr;
    FrostedSpinner *spinner_ = nullptr;
    SeekFeedbackOverlay *seek_feedback_ = nullptr;

    // Main HUD overlay (fades + shifts together)
    wnk::ui::View *hud_ = nullptr;
    PlayerScrimOverlay *dark_scrims_ = nullptr;
    wnk::ui::Row *top_left_row_ = nullptr;
    PlayerIconButton *back_btn_ = nullptr;
    PlayerIconButton *restart_btn_ = nullptr;

    wnk::ui::Row *center_row_ = nullptr;
    SpiralSkipButton *center_rew_ = nullptr;
    PlayerIconButton *center_play_ = nullptr;
    SpiralSkipButton *center_fwd_ = nullptr;

    // Bottom HUD stack
    wnk::ui::Column *bottom_area_ = nullptr;
    wnk::ui::Column *title_block_ = nullptr;
    wnk::ui::Label *title_ = nullptr;
    wnk::ui::Label *series_line_ = nullptr;
    wnk::ui::Label *source_ = nullptr;
    wnk::ui::Label *torrent_info_ = nullptr;
    wnk::ui::Row *bar_badge_row_ = nullptr;

    // Skip / Next pills (placed in a dedicated overlay layer so they can show even when hud_ is hidden)
    wnk::ui::View *pills_layer_ = nullptr;
    CountdownPillButton *skip_intro_pill_ = nullptr;
    CountdownPillButton *next_ep_pill_ = nullptr;

    TimelinePill *timeline_ = nullptr;
    wnk::ui::Row *buttons_row_ = nullptr;
    SpiralSkipButton *bot_rew_ = nullptr;
    PlayerIconButton *bot_play_ = nullptr;
    SpiralSkipButton *bot_fwd_ = nullptr;
    PlayerIconButton *aspect_btn_ = nullptr;
    PlayerIconButton *episodes_btn_ = nullptr;
    PlayerIconButton *sources_btn_ = nullptr;
    PlayerIconButton *subtitles_btn_ = nullptr;
    PlayerIconButton *audio_btn_ = nullptr;

    // Episode sidebar
    EpisodeSidebar *episode_sidebar_ = nullptr;

    double playback_start_ms_ = 0;
    player::VideoQualityInfo detected_quality_;

    // Animation & input state
    double last_input_ms_ = 0;
    bool was_controls_visible_ = false;
    bool dialog_was_open_ = false;
    wnk::Point last_pointer_pos_{-1.0f, -1.0f};
    wnk::ui::Smoothed hud_alpha_{0.0f, 0.0f, 12.0f, 0.0f};
    wnk::ui::Smoothed title_shift_y_{0.0f, 0.0f, 12.0f, 0.0f};
    wnk::ui::Smoothed scrim_alpha_{0.0f, 0.0f, 12.0f, 0.0f};

    wnk::async::Lifetime life_;
    wnk::async::CancellationSource torrent_cancel_;
    std::string torrent_hash_;
    double torrent_polled_ms_ = 0;
    bool torrent_polling_ = false;
};

}  // namespace csweb::ui
