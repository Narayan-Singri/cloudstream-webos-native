// SPDX-License-Identifier: GPL-3.0-or-later
//
// Player UI widgets implementing the Apple-glass monochrome TV player design system.
#pragma once

#include "library/library.hpp"
#include "ui/widgets/glass.hpp"
#include "ui/widgets/icons.hpp"
#include "ui/widgets/seek_bar.hpp"

#include "wnk/ui/anim.hpp"
#include "wnk/ui/widgets.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace csweb::ui {

// Formats microseconds as h:mm:ss (or m:ss under 1 hour), with optional leading '-' for remaining time.
std::string format_player_time(int64_t us, bool remaining = false);

// Subtle top (25%) and bottom (40%) black-to-transparent gradient scrims behind player controls.
class PlayerScrimOverlay : public wnk::ui::View {
 public:
    PlayerScrimOverlay();
    ~PlayerScrimOverlay() override;

 protected:
    void draw(wnk::ui::Ui &ui) override;

 private:
    wnk::render::Renderer *renderer_ = nullptr;
    wnk::render::TextureId top_tex_ = wnk::render::kNoTexture;
    wnk::render::TextureId bot_tex_ = wnk::render::kNoTexture;
};

// Frosted translucent white loading spinner (no background container, smooth rotation).
class FrostedSpinner : public wnk::ui::View {
 public:
    explicit FrostedSpinner(float size = 88.0f);
    ~FrostedSpinner() override;

 protected:
    wnk::Size measure_content(wnk::ui::Ui &ui, wnk::Size available) override;
    void update(wnk::ui::Ui &ui, float dt) override;
    void draw(wnk::ui::Ui &ui) override;

 private:
    float size_;
    float angle_rad_ = 0.0f;
    int tex_size_ = 0;
    wnk::render::Renderer *renderer_ = nullptr;
    wnk::render::TextureId tex_ = wnk::render::kNoTexture;
};

// Frosted or Floating icon button:
//   - Frosted: light-grey frosted circle/pill, white icon; hover/focus -> white fill + black icon + scale + label below.
//   - Floating: transparent background, white icon; hover/focus -> stays transparent + label animates in below.
class PlayerIconButton : public wnk::ui::Button {
 public:
    enum class Mode { Frosted, Floating };

    PlayerIconButton(std::string icon, std::string label, Mode mode, wnk::ui::ClickHandler on_click,
                     float size = 56.0f, bool reveal_label = true);

    PlayerIconButton &set_icon(std::string icon);
    PlayerIconButton &set_label(std::string label);
    PlayerIconButton &set_selected(bool on);

 protected:
    wnk::Size measure_content(wnk::ui::Ui &ui, wnk::Size available) override;
    void layout_content(wnk::ui::Ui &ui, const wnk::Rect &content) override;
    void update(wnk::ui::Ui &ui, float dt) override;
    void draw(wnk::ui::Ui &ui) override;
    void draw_over(wnk::ui::Ui &ui) override;
    bool on_action(wnk::ui::Ui &ui, const wnk::input::ActionEvent &e) override;

 private:
    Mode mode_;
    std::string icon_;
    std::string label_text_;
    float size_;
    bool reveal_label_;
    bool selected_ = false;
    bool shown_dark_ = false;
    double press_until_ms_ = 0;

    wnk::ui::Smoothed focus_t_{0.0f, 0.0f, 12.0f, 0.0f};
    wnk::ui::Smoothed scale_{1.0f, 1.0f, 14.0f, 0.0f};
    glass::Surface surface_;
    IconView *icon_light_ = nullptr;
    IconView *icon_dark_ = nullptr;
};

// Frosted spiral/circular-arrow skip button (-10 / +10) with NO background container and NO hover label.
// The glyph itself is rendered with a frosted translucent look and displays the dynamic skip seconds.
class SpiralSkipButton : public wnk::ui::Button {
 public:
    SpiralSkipButton(bool forward, int seconds, wnk::ui::ClickHandler on_click, float size = 76.0f);
    ~SpiralSkipButton() override;

    SpiralSkipButton &set_seconds(int seconds);
    int seconds() const { return seconds_; }
    bool forward() const { return forward_; }

 protected:
    wnk::Size measure_content(wnk::ui::Ui &ui, wnk::Size available) override;
    void update(wnk::ui::Ui &ui, float dt) override;
    void draw(wnk::ui::Ui &ui) override;
    bool on_action(wnk::ui::Ui &ui, const wnk::input::ActionEvent &e) override;

 private:
    void ensure_texture(wnk::render::Renderer &r);

    bool forward_;
    int seconds_;
    float size_;
    double press_until_ms_ = 0;
    wnk::ui::Smoothed scale_{1.0f, 1.0f, 14.0f, 0.0f};
    wnk::ui::Smoothed focus_t_{0.0f, 0.0f, 12.0f, 0.0f};

    wnk::render::Renderer *renderer_ = nullptr;
    wnk::render::TextureId tex_ = wnk::render::kNoTexture;
    int tex_size_ = 0;
};

// Non-focusable center seek feedback animation (controls hidden):
// Single frosted ±N spiral icon that rotates once like a spring in its own direction on each press,
// accumulating seconds (10, 20, 30...) and fading out shortly after the last press.
class SeekFeedbackOverlay : public wnk::ui::View {
 public:
    SeekFeedbackOverlay();
    ~SeekFeedbackOverlay() override;

    void trigger(bool forward, int delta_seconds, double now_ms);
    void clear();
    bool active() const { return alpha_.value > 0.01f; }

 protected:
    void update(wnk::ui::Ui &ui, float dt) override;
    void draw(wnk::ui::Ui &ui) override;

 private:
    bool forward_ = true;
    int total_seconds_ = 0;
    double last_trigger_ms_ = 0;
    wnk::ui::Smoothed spin_offset_{0.0f, 0.0f, 14.0f, 0.0f};
    wnk::ui::Smoothed alpha_{0.0f, 0.0f, 10.0f, 0.0f};

    wnk::render::Renderer *renderer_ = nullptr;
    wnk::render::TextureId tex_ = wnk::render::kNoTexture;
    int tex_size_ = 0;
    float last_drawn_angle_ = -999.0f;
    bool last_drawn_fwd_ = true;
};

// Pill-shaped frosted button with left-to-right white fill-sweep countdown (Skip Intro / Next Episode).
class CountdownPillButton : public wnk::ui::Button {
 public:
    CountdownPillButton(std::string label, double duration_sec, wnk::ui::ClickHandler on_trigger);

    void start(double now_ms);
    void cancel();
    bool active() const { return active_; }
    bool cancelled() const { return cancelled_; }
    void set_label(std::string label);

 protected:
    wnk::Size measure_content(wnk::ui::Ui &ui, wnk::Size available) override;
    void update(wnk::ui::Ui &ui, float dt) override;
    void draw(wnk::ui::Ui &ui) override;

 private:
    std::string label_;
    double duration_sec_;
    double start_ms_ = 0;
    bool active_ = false;
    bool cancelled_ = false;
    bool fired_ = false;
    float progress_ = 0.0f;
    glass::Surface surface_;
};

// Clickable/focusable right-hand time readout in the TimelinePill (toggles total vs -remaining).
class TimeToggleButton : public wnk::ui::Button {
 public:
    explicit TimeToggleButton(std::function<void()> on_toggle);

    void set_text(std::string text);

 protected:
    wnk::Size measure_content(wnk::ui::Ui &ui, wnk::Size available) override;
    void draw(wnk::ui::Ui &ui) override;

 private:
    std::string text_ = "0:00";
};

// Floating frosted pill containing: [current time] [SeekBar] [total / -remaining time].
class TimelinePill : public wnk::ui::View {
 public:
    TimelinePill(SeekBar::SeekFn on_seek, SeekBar::ScrubFn on_scrub, std::function<void()> on_toggle_remaining);

    SeekBar &seek_bar() { return *seek_bar_; }
    TimeToggleButton &time_toggle() { return *right_time_; }
    void set_times(int64_t pos_us, int64_t dur_us, bool live, bool show_remaining);

 protected:
    wnk::Size measure_content(wnk::ui::Ui &ui, wnk::Size available) override;
    void layout_content(wnk::ui::Ui &ui, const wnk::Rect &content) override;
    void draw(wnk::ui::Ui &ui) override;

 private:
    glass::Surface surface_;
    wnk::ui::Label *left_time_ = nullptr;
    SeekBar *seek_bar_ = nullptr;
    TimeToggleButton *right_time_ = nullptr;
};

// Right-side frosted translucent Episode List sidebar with remote, wheel, and pointer-edge auto-scroll.
class EpisodeSidebar : public wnk::ui::View {
 public:
    using SelectFn = std::function<void(wnk::ui::Ui &, size_t index)>;
    using CloseFn = std::function<void(wnk::ui::Ui &)>;

    EpisodeSidebar(SelectFn on_select, CloseFn on_close);

    void populate(const std::vector<library::EpisodeRef> &episodes, size_t current_index,
                  const std::function<int(const library::EpisodeRef &)> &progress_pct);
    void open(wnk::ui::Ui &ui);
    void close();
    bool is_open() const { return open_; }

 protected:
    wnk::Size measure_content(wnk::ui::Ui &ui, wnk::Size available) override;
    void layout_content(wnk::ui::Ui &ui, const wnk::Rect &content) override;
    void update(wnk::ui::Ui &ui, float dt) override;
    void draw(wnk::ui::Ui &ui) override;
    bool on_action(wnk::ui::Ui &ui, const wnk::input::ActionEvent &e) override;

 private:
    SelectFn on_select_;
    CloseFn on_close_;
    bool open_ = false;
    wnk::ui::Smoothed slide_{1.0f, 1.0f, 12.0f, 0.0f};  // 0 = open, 1 = offscreen right
    glass::Surface surface_;
    wnk::ui::Label *header_ = nullptr;
    wnk::ui::Label *arrow_up_ = nullptr;
    wnk::ui::Label *arrow_down_ = nullptr;
    wnk::ui::ScrollView *scroll_ = nullptr;
    wnk::ui::Column *list_ = nullptr;
    wnk::ui::View *current_btn_ = nullptr;
};

}  // namespace csweb::ui
