// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/home_screen.hpp"

#include "core/guard.hpp"
#include "settings/preferences.hpp"
#include "ui/dialogs/clear_watch_history.hpp"
#include "ui/theme/home_tokens.hpp"
#include "ui/theme/theme.hpp"
#include "ui/widgets/art.hpp"
#include "ui/widgets/glass.hpp"
#include "ui/widgets/glass_dialog.hpp"
#include "ui/widgets/icons.hpp"
#include "ui/widgets/pill_button.hpp"
#include "ui/widgets/poster_card.hpp"
#include "ui/widgets/top_bar.hpp"
#include "ui/widgets/type_chips.hpp"

#include "wnk/log.hpp"
#include "wnk/ui/ui.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <memory>
#include <set>

namespace csweb::ui {

using namespace wnk::ui;
using settings::kHomeProvider;
using settings::kNoneProvider;
using settings::kRandomProvider;

namespace {
constexpr const char *kCat = "csweb";
const wnk::Size kPosterCell{theme::kPosterW, theme::kPosterH + 56};
const wnk::Size kStillCell{theme::kStillW, theme::kStillH + 56};
constexpr float kTopClear = 200.0f;

float smoothstep01(float edge0, float edge1, float x) {
    const float t = std::clamp((x - edge0) / std::max(0.0001f, edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Shimmering skeleton matching the full-screen hero + peeking first row layout.
class HomeSkeleton : public View {
 public:
    explicit HomeSkeleton(const std::vector<library::Resume> &resume) : resume_(resume) { set_width(Dim::fill()); }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size available) override {
        const float row1_h = resume_.empty() ? (theme::kPosterH + 106.0f) : (theme::kStillH + 106.0f);
        return {available.w, 1080.0f + row1_h};
    }

    void draw(Ui &ui) override {
        auto &r = ui.renderer();
        const wnk::Rect f = frame();
        const float now = static_cast<float>(ui.now_ms());
        const wnk::render::Color base = theme::kPlaceholder;
        auto pulse = [&](const wnk::Rect &rect, float radius) {
            const float phase = rect.x * 0.0020f + rect.y * 0.0010f;
            const float a = 0.52f + 0.28f * (0.5f + 0.5f * std::sin(now * 0.0038f - phase));
            r.fill_rect(rect, ui.fade(base.with_alpha(a)), radius);
        };

        const float hx = f.x + theme::kSafeX;
        float hy = f.y + home_tokens::kHeroTopSpacer - 44.0f;
        hy -= 68.0f;
        pulse({hx, hy, 184.0f, 68.0f}, 34.0f);
        pulse({hx + 202.0f, hy, 68.0f, 68.0f}, 34.0f);
        hy -= 26.0f + 14.0f;
        pulse({hx, hy, 640.0f, 14.0f}, 7.0f);
        hy -= 10.0f + 14.0f;
        pulse({hx, hy, 720.0f, 14.0f}, 7.0f);
        hy -= 18.0f + 16.0f;
        pulse({hx, hy, 310.0f, 16.0f}, 8.0f);
        hy -= 18.0f + 58.0f;
        pulse({hx, hy, 340.0f, 58.0f}, 12.0f);

        float ry = f.y + home_tokens::kHeroTopSpacer;
        const float card_w = resume_.empty() ? theme::kPosterW : theme::kStillW;
        const float card_h = resume_.empty() ? theme::kPosterH : theme::kStillH;
        pulse({hx, ry, 280.0f, 26.0f}, 10.0f);
        ry += 48.0f;
        for (int col = 0; col < 7; ++col) {
            const float cx = hx + col * (card_w + 28.0f);
            if (cx >= f.right()) break;
            pulse({cx, ry, card_w, card_h}, theme::kTileRadius);
        }
    }

 private:
    const std::vector<library::Resume> &resume_;
};

}  // namespace

// ====================================================================================================
// HeroBackdropLayer: fixed 1920x1080 full-bleed sharp + pre-blurred layers cross-dissolved on decode
// ====================================================================================================
class HeroBackdropLayer : public View {
 public:
    HeroBackdropLayer() {
        set_width(Dim::fill());
        set_height(Dim::fill());
        prev_img_ = &add<ImageView>();
        prev_img_->set_fit(ImageFit::Cover);
        prev_img_->set_visible(false);

        curr_img_ = &add<ImageView>();
        curr_img_->set_fit(ImageFit::Cover);
        curr_img_->set_visible(false);
    }

    ~HeroBackdropLayer() override {
        if (renderer_ != nullptr) {
            if (blur_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(blur_tex_);
            if (prev_blur_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(prev_blur_tex_);
        }
    }

    void set_url(const std::string &url) {
        if (url == url_) return;
        if (!url_.empty() && curr_img_->state() == ImageView::State::Ready) {
            prev_img_->set_url(url_);
            prev_img_->set_visible(true);
            prev_img_->set_opacity(1.0f);
            if (prev_blur_tex_ != wnk::render::kNoTexture && renderer_ != nullptr) {
                renderer_->destroy_texture(prev_blur_tex_);
            }
            prev_blur_tex_ = blur_tex_;
            blur_tex_ = wnk::render::kNoTexture;
            blur_id_ = 0;
            // Wait until incoming image is decoded before starting the 900ms cross-dissolve (no pop/blank).
            waiting_decode_ = true;
            crossfade_t_ = 0.0f;
            curr_img_->set_opacity(0.0f);
        } else {
            prev_img_->set_visible(false);
            waiting_decode_ = false;
            crossfade_t_ = 1.0f;
            curr_img_->set_opacity(1.0f);
        }
        url_ = url;
        curr_img_->set_url(url);
        curr_img_->set_visible(!url.empty());
        blur_.set_url(url);
    }

    void set_blur_progress(float p) { p_ = std::clamp(p, 0.0f, 1.0f); }

    bool is_settled() const {
        return curr_img_->url().empty() || curr_img_->state() == ImageView::State::Ready ||
               curr_img_->state() == ImageView::State::Failed;
    }

 protected:
    void layout_content(Ui &ui, const wnk::Rect &content) override {
        prev_img_->layout(ui, content);
        curr_img_->layout(ui, content);
    }

    void update(Ui &, float dt) override {
        if (waiting_decode_) {
            if (curr_img_->state() == ImageView::State::Ready || curr_img_->state() == ImageView::State::Failed ||
                curr_img_->url().empty()) {
                waiting_decode_ = false;
                crossfade_t_ = 0.0f;
            } else {
                curr_img_->set_opacity(0.0f);
                return;
            }
        }
        if (crossfade_t_ < 1.0f) {
            crossfade_t_ = std::min(1.0f, crossfade_t_ + dt / home_tokens::kHeroBackdropCrossfadeSec);
            const float cf = smoothstep01(0.0f, 1.0f, crossfade_t_);
            curr_img_->set_opacity(cf);
            if (prev_img_->visible()) {
                // Keep outgoing layer solid beneath incoming fade-in, or fade out smoothly at end.
                prev_img_->set_opacity(1.0f - cf * 0.25f);
                if (crossfade_t_ >= 1.0f) {
                    prev_img_->set_visible(false);
                    prev_img_->set_url({});
                    if (prev_blur_tex_ != wnk::render::kNoTexture && renderer_ != nullptr) {
                        renderer_->destroy_texture(prev_blur_tex_);
                        prev_blur_tex_ = wnk::render::kNoTexture;
                    }
                }
            }
        } else {
            curr_img_->set_opacity(1.0f);
        }
    }

    void draw_over(Ui &ui) override {
        const wnk::Rect f = frame();
        if (url_.empty()) {
            ui.renderer().fill_rect(f, ui.fade(theme::kBackground));
            return;
        }
        auto &r = ui.renderer();
        const auto &b = blur_.image();
        if (b && b->width > 0 && b->id != blur_id_) {
            if (renderer_ != nullptr && blur_tex_ != wnk::render::kNoTexture) {
                renderer_->destroy_texture(blur_tex_);
            }
            renderer_ = &r;
            blur_id_ = b->id;
            blur_tex_ = r.create_texture(b->width, b->height, b->rgba.data());
        }

        // Cross-fade the pre-blurred layer opacity from 0 to 1 with scroll progress p (no per-frame blur).
        const float cf = waiting_decode_ ? 0.0f : smoothstep01(0.0f, 1.0f, crossfade_t_);
        if (p_ > 0.005f) {
            const float os = home_tokens::kHeroBlurOverscan;
            const wnk::Rect bd{f.x - f.w * (os - 1.0f) * 0.5f, f.y - f.h * (os - 1.0f) * 0.5f, f.w * os, f.h * os};
            if (prev_blur_tex_ != wnk::render::kNoTexture && cf < 0.995f) {
                r.draw_image(prev_blur_tex_, bd, ui.fade(home_tokens::kWhite.with_alpha(p_ * (1.0f - cf))));
            }
            if (blur_tex_ != wnk::render::kNoTexture && cf > 0.005f) {
                r.draw_image(blur_tex_, bd, ui.fade(home_tokens::kWhite.with_alpha(p_ * cf)));
            }
        }

        // Subtle dark gradient scrim only behind bottom-left text & bottom edge (pure black, no coloured tint).
        const float scrim_k = 1.0f - p_ * 0.45f;
        const wnk::render::Color black = theme::Color::hex(0x000000FF);
        draw_ramp(ui, {f.x, f.y, f.w * 0.58f, f.h}, black, 0.58f * scrim_k, 0.0f, true);
        const float bh = f.h * 0.52f;
        draw_ramp(ui, {f.x, f.y + f.h - bh, f.w, bh}, black, 0.0f, 0.72f * scrim_k, false);

        if (b && b->width > 0) {
            glass::publish(ui, {b, f, 0.35f, 0.45f, 0.25f, false});
        }
    }

 private:
    std::string url_;
    ImageView *prev_img_ = nullptr;
    ImageView *curr_img_ = nullptr;
    glass::BlurSource blur_;
    wnk::render::Renderer *renderer_ = nullptr;
    wnk::render::TextureId blur_tex_ = wnk::render::kNoTexture;
    wnk::render::TextureId prev_blur_tex_ = wnk::render::kNoTexture;
    uint64_t blur_id_ = 0;
    float p_ = 0.0f;
    bool waiting_decode_ = false;
    float crossfade_t_ = 1.0f;
};

// ====================================================================================================
// HeroDots: bottom-center carousel pagination dots aligned on the hero buttons row
// ====================================================================================================
class HeroDots : public View {
 public:
    HeroDots() { set_focusable(false); }
    void set(size_t count, size_t active) {
        count_ = std::min<size_t>(count, 7);
        active_ = count_ > 0 ? (active % count_) : 0;
    }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size) override {
        if (count_ <= 1) return {0, 0};
        return {static_cast<float>(count_ - 1) * 18.0f + 32.0f, 12.0f};
    }

    void draw(Ui &ui) override {
        if (count_ <= 1) return;
        auto &r = ui.renderer();
        const wnk::Rect f = frame();
        const float dot_h = 8.0f;
        const float active_w = 28.0f;
        const float gap = 10.0f;
        const float total_w = active_w + static_cast<float>(count_ - 1) * dot_h + static_cast<float>(count_ - 1) * gap;
        float x = f.x + (f.w - total_w) * 0.5f;
        const float y = f.y + (f.h - dot_h) * 0.5f;
        for (size_t i = 0; i < count_; ++i) {
            const bool act = (i == active_);
            const float w = act ? active_w : dot_h;
            r.fill_rect({x, y, w, dot_h}, ui.fade(act ? home_tokens::kDotActive : home_tokens::kDotInactive), dot_h * 0.5f);
            x += w + gap;
        }
    }

 private:
    size_t count_ = 0, active_ = 0;
};

// ====================================================================================================
// HeaderBlurBand: two stacked blur layers directly below TopBar so scrolling rows blur underneath it
// ====================================================================================================
class HeaderBlurBand : public View {
 public:
    HeaderBlurBand() {
        set_focusable(false);
        set_width(Dim::fill());
        set_height(Dim::fixed(home_tokens::kHeaderBlurBandH));
        set_align(Align::Stretch, Align::Start);
    }

 protected:
    void draw(Ui &ui) override {
        const wnk::Rect f = frame();
        const float a = ui.alpha();
        if (a <= 0.01f) return;
        light_.draw(ui, f, 0.0f, home_tokens::header_blur_light(), a);
        strong_.draw(ui, {f.x, f.y, f.w, f.h * 0.72f}, 0.0f, home_tokens::header_blur_strong(), a);
    }

 private:
    glass::Surface light_;
    glass::Surface strong_;
};

// ====================================================================================================
// EdgeHintOverlay: subtle optional chevron hint at left/right edge zone on pointer hover
// ====================================================================================================
class EdgeHintOverlay : public View {
 public:
    EdgeHintOverlay() {
        set_focusable(false);
        set_width(Dim::fill());
        set_height(Dim::fill());
        left_icon_ = &add<IconView>(icon_url("back"));
        right_icon_ = &add<IconView>(icon_url("chevron-right"));
        left_icon_->set_visible(false);
        right_icon_->set_visible(false);
    }

    void set_side(int side) {
        side_ = side;
        left_icon_->set_visible(side < 0);
        right_icon_->set_visible(side > 0);
    }

 protected:
    void layout_content(Ui &ui, const wnk::Rect &c) override {
        const float sz = 36.0f;
        const float y = c.y + (home_tokens::kHeroTopSpacer - 100.0f) * 0.5f;
        left_icon_->layout(ui, {c.x + 36.0f, y, sz, sz});
        right_icon_->layout(ui, {c.x + c.w - 36.0f - sz, y, sz, sz});
    }

    void update(Ui &, float dt) override {
        alpha_.target = (side_ != 0) ? 0.55f : 0.0f;
        alpha_.step(dt);
        set_opacity(alpha_.value);
    }

 private:
    int side_ = 0;
    Smoothed alpha_{0.0f, 0.0f, 10.0f, 0.0f};
    IconView *left_icon_ = nullptr;
    IconView *right_icon_ = nullptr;
};

// ====================================================================================================
// HomeScreen
// ====================================================================================================

HomeScreen::HomeScreen(app::Services &s) : Screen("Home"), s_(s) {
    name = "home";

    // Layer 1: Full-screen fixed hero backdrop (sharp + pre-blurred cross-fade)
    backdrop_ = &add<HeroBackdropLayer>();
    backdrop_->set_visible(false);

    // Layer 2: Scrollable rows container (first row peeks at bottom of 1080p screen)
    scroll_ = &add<ScrollView>();
    scroll_->margin = 180;
    auto &page = scroll_->add<Column>(0);
    page.set_width(Dim::fill());

    hero_spacer_ = &page.add<View>();
    hero_spacer_->set_width(Dim::fill()).set_height(Dim::fixed(home_tokens::kHeroTopSpacer));

    skeleton_ = &page.add<HomeSkeleton>(resume_);
    skeleton_->set_visible(false);

    content_ = &page.add<Column>(28);
    content_->set_width(Dim::fill());
    content_->set_padding({theme::kSafeX, 0, theme::kSafeX, 100});

    state_ = &content_->add<Column>(24);
    state_->set_visible(false);
    state_text_ = &state_->add<Label>("", TextRole::Title);
    state_text_->set_max_lines(3);
    state_button_ = &state_->add<PillButton>("Open extensions", "extensions", PillButton::Style::Primary, [this](Ui &ui) {
        if (state_action_ == StateAction::Extensions) s_.router->open_extensions(ui);
        else open_provider_picker(ui);
    });
    state_button_->name = "home.state.action";
    state_button_->set_visible(false);

    // Task 4: Clear history button right-aligned on the Continue Watching header row, frosted like ">"
    resume_title_ = &content_->add<wnk::ui::Row>(20);
    resume_title_->set_width(Dim::fill());
    resume_title_->set_align(Align::Stretch, Align::Center);
    resume_title_->add<Label>("Continue Watching").set_bold(true).set_font_size(theme::kHeadline).set_color(home_tokens::kWhite);
    auto &resume_spacer = resume_title_->add<View>();
    resume_spacer.set_width(Dim::fill());
    auto &clear_resume = resume_title_->add<PillButton>("Clear history", "trash", PillButton::Style::Glass,
                                                        [this](Ui &ui) {
        confirm_clear_watch_history(ui, s_, [this](Ui &u) {
            u.focus(backdrop_->visible() ? static_cast<View *>(hero_play_) : static_cast<View *>(top_->current_tab()));
        });
    }, 56);
    clear_resume.set_frosted(true);
    clear_resume.set_glow_enabled(false);
    clear_resume.name = "home.resume.clear";

    resume_rail_ = &content_->add<CollectionView>(Axis::Horizontal, 1, kStillCell, 28);
    resume_rail_->set_width(Dim::fill());
    resume_rail_->set_height(Dim::fixed(kStillCell.h + 40));
    resume_rail_->name = "home.resume";
    resume_rail_->on_activate = [this](Ui &ui, size_t i) {
        if (i >= resume_.size()) return;
        const auto &r = resume_[i];
        runtime::SearchResult item;
        item.name = r.show.name;
        item.url = r.show.url;
        item.api_name = r.show.provider;
        item.type = r.show.type;
        item.poster_url = r.show.poster_url;
        item.year = r.show.year;
        s_.router->open_details(ui, r.show.provider, item, true);
    };

    because_title_ = &content_->add<Label>("");
    because_title_->set_bold(true).set_font_size(theme::kHeadline).set_color(home_tokens::kWhite);
    because_title_->set_visible(false);
    because_rail_ = &content_->add<CollectionView>(Axis::Horizontal, 1, kPosterCell, 28);
    because_rail_->set_width(Dim::fill());
    because_rail_->set_height(Dim::fixed(kPosterCell.h + 40));
    because_rail_->set_visible(false);
    because_rail_->name = "home.because";
    because_rail_->on_activate = [this](Ui &ui, size_t i) {
        if (i < because_items_.size()) s_.router->open_details(ui, because_provider_, because_items_[i]);
    };

    rows_box_ = &content_->add<Column>(26);
    rows_box_->set_visible(false);

    // Layer 3: Fixed bottom-left hero info block + bottom-center pagination dots aligned with buttons
    hero_ = &add<Column>(14);
    hero_->set_width(Dim::fixed(900 + theme::kSafeX)).set_height(Dim::fill());
    const float hero_btn_bottom = 1080.0f - home_tokens::kHeroTopSpacer + 40.0f;
    hero_->set_padding({theme::kSafeX, 0, 0, hero_btn_bottom});
    hero_->set_align(Align::Start, Align::End);
    hero_->set_justify(Align::End);
    hero_->set_visible(false);

    hero_title_ = &hero_->add<Label>("", TextRole::Title);
    hero_title_->set_font_size(theme::kHero).set_bold(true).set_color(home_tokens::kWhite).set_max_lines(2);
    hero_meta_ = &hero_->add<Label>("");
    hero_meta_->set_color(home_tokens::kHeroMetaColor).set_font_size(theme::kBody);
    hero_plot_ = &hero_->add<Label>("");
    hero_plot_->set_color(home_tokens::kHeroPlotColor).set_font_size(theme::kLabel).set_max_lines(3);
    hero_tagline_ = &hero_->add<Label>("");
    hero_tagline_->set_color(home_tokens::kWhite).set_bold(true).set_font_size(theme::kCaption);
    hero_tagline_->set_visible(false);

    auto &buttons = hero_->add<wnk::ui::Row>(16);
    buttons.set_padding({0, 12, 0, 0});
    hero_play_ = &buttons.add<PillButton>("Details", "info", PillButton::Style::Primary, [this](Ui &ui) {
        if (!hero_item_.url.empty()) s_.router->open_details(ui, provider_, hero_item_);
    }, 68);
    hero_play_->name = "home.hero.open";
    hero_play_->set_glow_enabled(false);

    hero_next_ = &buttons.add<PillButton>("", "chevron-right", PillButton::Style::Glass,
                                          [this](Ui &) { advance_hero(1); }, 68);
    hero_next_->accessible_label = "Next featured title";
    hero_next_->set_frosted(true);
    hero_next_->set_glow_enabled(false);

    // Task 2: Vertical center aligned with the 68px Details & > buttons on the same horizontal row
    hero_dots_ = &add<HeroDots>();
    hero_dots_->set_align(Align::Center, Align::End);
    hero_dots_->set_padding({0, 0, 0, hero_btn_bottom + (68.0f - 12.0f) * 0.5f});
    hero_dots_->set_visible(false);

    edge_hint_ = &add<EdgeHintOverlay>();

    // Layer 4: Double-blur band directly below TopBar
    header_blur_ = &add<HeaderBlurBand>();
    header_blur_->set_opacity(0.0f);

    // Layer 5: Unmodified TopBar / NavBar floating above everything
    top_ = &add<TopBar>(*s_.router, app::Router::Tab::Home);
    top_->follow(scroll_);
    provider_button_ = &top_->right().add<PillButton>("Source", "chevron-down", PillButton::Style::Glass,
                                                     [this](Ui &ui) { open_provider_picker(ui); }, 60);
    provider_button_->name = "home.provider";
    provider_button_->set_panel_frost(true);  // Task 1: exact NavBar glass::panel_style() recipe

    library_sub_ = s_.library->changed.subscribe([this] { rebuild_resume(); });
    profile_sub_ = s_.profile_changed.subscribe([this] {
        Ui *u = this->ui();
        if (u == nullptr) return;
        refresh(*u);
        if (s_.router->nav().top() == this) u->focus(top_->current_tab());
    });
    rebuild_resume();

    plugins_sub_ = s_.plugins_changed.subscribe([this] {
        if (Ui *u = ui()) refresh(*u);
    });
}

HomeScreen::~HomeScreen() { cancel_requests(); }

bool HomeScreen::is_ready() const {
    if (ready_) return true;
    if (hero_ready_ && !rows_.empty() && backdrop_ && backdrop_->is_settled()) {
        return true;
    }
    return false;
}

void HomeScreen::focus_initial(Ui &ui) {
    if (hero_->visible() && hero_play_) ui.focus(hero_play_);
    else if (top_) ui.focus(top_->current_tab());
}

void HomeScreen::on_show(Ui &ui) {
    Screen::on_show(ui);
    if (!shown_) ui.focus(top_->current_tab());
    shown_ = true;
    refresh(ui);
}

void HomeScreen::on_hide(Ui &ui) {
    hero_idle_ms_ = 0.0;
    edge_side_ = 0;
    edge_dwell_ms_ = 0.0;
    if (edge_hint_) edge_hint_->set_side(0);
    Screen::on_hide(ui);
}

View *HomeScreen::first_row_rail() const {
    if (resume_rail_->visible()) return resume_rail_;
    if (because_rail_->visible()) return because_rail_;
    for (const auto &r : rows_) {
        if (r->rail && r->rail->visible()) return r->rail;
    }
    return nullptr;
}

bool HomeScreen::on_action(Ui &ui, const wnk::input::ActionEvent &e) {
    if (e.phase == wnk::input::Phase::Release) return false;
    using wnk::input::Action;
    View *f = ui.focused();
    if (f == hero_play_ && e.action == Action::Left) {
        advance_hero(-1);
        return true;
    }
    if (f == hero_next_ && e.action == Action::Right) {
        advance_hero(1);
        return true;
    }
    if (e.action == Action::Up && hero_->visible() && f != nullptr) {
        View *first = first_row_rail();
        if (first != nullptr && (f == first || first->is_ancestor_of(f))) {
            scroll_->scroll_to(0.0f, true);
            hero_play_->set_enabled(true);
            hero_next_->set_enabled(true);
            ui.focus(hero_play_);
            return true;
        }
    }
    return false;
}

void HomeScreen::update_because() {
    if (resume_.empty()) {
        because_key_.clear();
        because_items_.clear();
        because_title_->set_visible(false);
        because_rail_->set_visible(false);
        return;
    }
    const library::Show show = resume_.front().show;
    const std::string key = show.provider + "\n" + show.url;
    if (key == because_key_ || because_loading_) return;
    if (s_.runtime->state() != runtime::RuntimeClient::State::Ready || !s_.plugins->provider(show.provider)) return;
    because_loading_ = true;
    auto details = std::make_shared<runtime::Details>();
    s_.runtime->request({{"op", "details"}, {"provider", show.provider}, {"url", show.url}},
                        [details](const nlohmann::json &e) {
                            if (e.value("event", "") == "details") *details = runtime::parse_details(e);
                        },
                        core::guarded(life_.weak(), [this, show, key, details](bool ok, const std::string &) {
                            because_loading_ = false;
                            because_key_ = key;
                            because_items_ = ok ? details->recommendations : std::vector<runtime::SearchResult>{};
                            because_provider_ = show.provider;
                            const bool any = !because_items_.empty();
                            WNK_LOGI(kCat, "home: %zu recommendations after %s", because_items_.size(), show.name.c_str());
                            because_title_->set_text("Because you watched " + show.name);
                            because_title_->set_visible(any && !loading_);
                            because_rail_->set_visible(any && !loading_);
                            because_rail_->set_items(because_items_.size(), [this](Ui &, size_t i) {
                                const auto &it = because_items_[i];
                                auto card = std::make_unique<PosterCard>(it.name, it.poster_url,
                                                                   it.year > 0 ? std::to_string(it.year) : std::string());
                                card->image_aspect = 1.5f;
                                return card;
                            });
                            update_because();
                        }));
}

void HomeScreen::rebuild_resume() {
    resume_ = s_.library->get().resume_list();
    update_because();
    resume_title_->set_visible(!resume_.empty() && !loading_);
    resume_rail_->set_visible(!resume_.empty() && !loading_);
    resume_rail_->set_items(resume_.size(), [this](Ui &, size_t i) {
        const auto &r = resume_[i];
        auto card = std::make_unique<PosterCard>(r.show.name, r.show.poster_url, r.episode.name);
        card->image_aspect = 9.0f / 16.0f;
        return card;
    });
}

void HomeScreen::cancel_requests() {
    for (auto id : requests_) s_.runtime->cancel(id);
    requests_.clear();
    pending_.clear();
    if (auto *imgs = glass::images()) {
        for (const auto &kv : hero_img_tickets_) imgs->cancel(kv.second);
    }
    hero_img_tickets_.clear();
}

std::string HomeScreen::chosen_provider() const {
    const std::string want = s_.settings->get_string(kHomeProvider);
    for (const auto &p : s_.plugins->providers()) {
        if (p.name == want) return p.name;
    }
    return {};
}

std::string HomeScreen::random_provider() const {
    std::vector<std::string> with_home;
    for (const auto &p : settings::preferred_providers(s_.plugins->providers(), settings::read_filters(*s_.settings), true))
        with_home.push_back(p.name);
    if (with_home.empty()) return {};
    return with_home[std::uniform_int_distribution<size_t>(0, with_home.size() - 1)(rng_)];
}

void HomeScreen::set_state_text(const std::string &text, StateAction action) {
    state_->set_visible(!text.empty());
    state_text_->set_text(text);
    state_action_ = action;
    state_button_->set_visible(action != StateAction::None);
    state_button_->set_text(action == StateAction::Extensions ? "Open extensions" : "Choose a source");
    state_button_->set_icon(action == StateAction::Extensions ? "extensions" : "chevron-down");
}

void HomeScreen::show_skeleton(bool shown) {
    loading_ = shown;
    skeleton_->set_visible(shown);
    if (shown) {
        state_->set_visible(false);
        set_banner(false);
        rows_box_->set_visible(false);
        resume_title_->set_visible(false);
        resume_rail_->set_visible(false);
        because_title_->set_visible(false);
        because_rail_->set_visible(false);
    } else {
        resume_title_->set_visible(!resume_.empty());
        resume_rail_->set_visible(!resume_.empty());
        because_title_->set_visible(!because_items_.empty() && !resume_.empty());
        because_rail_->set_visible(!because_items_.empty() && !resume_.empty());
    }
}

void HomeScreen::maybe_finish_loading() {
    if (!loading_) return;
    const bool all_done = requests_.empty() && pending_.empty();
    if (!all_done && rows_.size() < 3) return;
    if (all_done && rows_.empty()) {
        ready_ = true;
        show_skeleton(false);
        set_state_text(provider_ + " returned nothing. Try again later or choose another source.", StateAction::ChooseSource);
        return;
    }
    if (!hero_done_) {
        if (!hero_set_) pick_hero();
        if (hero_set_) return;
        hero_done_ = true;
        hero_ready_ = false;
    }
    show_skeleton(false);
    set_state_text("", StateAction::None);
    rows_box_->set_visible(true);
    set_banner(hero_ready_);
    if (!hero_ready_) ready_ = true;
}

void HomeScreen::refresh(Ui &ui) {
    update_because();
    if (s_.runtime->state() == runtime::RuntimeClient::State::Failed) {
        ready_ = true;
        show_skeleton(false);
        set_state_text("The plugin runtime could not start: " + s_.runtime->last_error(), StateAction::None);
        provider_button_->set_text("Source");
        return;
    }
    if (s_.plugins->installed().empty() && !s_.plugins->loading()) {
        ready_ = true;
        show_skeleton(false);
        set_state_text("No extensions installed yet. Add a repository, then install the plugins you want.",
                       StateAction::Extensions);
        provider_button_->set_text("Source");
        return;
    }
    const std::string want = chosen_provider();
    if (want.empty() && s_.plugins->loading()) {
        show_skeleton(true);
        return;
    }
    if (want == provider_ && (!rows_.empty() || !requests_.empty() || !pending_.empty())) {
        if (!loading_ && !rows_.empty()) {
            ready_ = true;
            set_state_text("", StateAction::None);
        }
        return;
    }
    load(ui, want);
}

void HomeScreen::load(Ui &ui, const std::string &provider) {
    cancel_requests();
    rows_.clear();
    rows_box_->clear_children();
    hero_pool_.clear();
    hero_details_cache_.clear();
    hero_index_ = 0;
    hero_idle_ms_ = 0.0;
    hero_set_ = false;
    hero_done_ = false;
    hero_ready_ = false;
    ready_ = false;
    set_banner(false);
    backdrop_->set_url({});
    provider_ = provider;
    provider_button_->set_text(provider.empty() ? "Source: none" : provider);
    if (provider.empty()) {
        ready_ = true;
        show_skeleton(false);
        set_state_text("Choose the source shown here, or use Search.", StateAction::ChooseSource);
        return;
    }
    const runtime::Provider *p = s_.plugins->provider(provider);
    if (!p || !p->has_main_page || p->main_page.empty()) {
        ready_ = true;
        show_skeleton(false);
        set_state_text(provider + " has no home page. Choose another source, or use Search.", StateAction::ChooseSource);
        return;
    }
    show_skeleton(true);
    WNK_LOGI(kCat, "home: %s, %zu sections%s", provider.c_str(), p->main_page.size(), p->sequential_main_page ? " (sequential)" : "");
    const double now = ui.now_ms();
    requested_ms_ = now;
    first_row_logged_ = false;
    for (size_t i = 0; i < p->main_page.size(); i++) {
        const double at = p->sequential_main_page ? now + double(i) * double(p->sequential_delay_ms) : now;
        pending_.push_back({static_cast<int>(i), at});
    }
}

void HomeScreen::update(Ui &ui, float dt) {
    Screen::update(ui, dt);
    const runtime::Provider *p = provider_.empty() ? nullptr : s_.plugins->provider(provider_);
    const bool sequential = p && p->sequential_main_page;
    while (!pending_.empty() && pending_.front().not_before_ms <= ui.now_ms() && (!sequential || requests_.empty())) {
        const int index = pending_.front().index;
        pending_.pop_front();
        request_section(ui, index);
    }
    if (hero_ready_ && !hero_img_logged_ && backdrop_ && backdrop_->is_settled()) {
        hero_img_logged_ = true;
        WNK_LOGI(kCat, "timing: hero image decoded");
    }

    // Compute normalized scroll-to-blur progress p once per frame
    const float sy = scroll_ ? scroll_->scroll_offset().y : 0.0f;
    const float raw_p = std::clamp(sy / home_tokens::kScrollBlurDistance, 0.0f, 1.0f);
    scroll_p_ = smoothstep01(0.0f, 1.0f, raw_p);

    // Info-block cross-fade (360ms with subtle 6px vertical drift)
    float info_alpha = 1.0f;
    float info_drift_y = 0.0f;
    if (info_fading_) {
        info_fade_t_ += dt / home_tokens::kHeroInfoCrossfadeSec;
        if (info_fade_t_ >= 0.5f && !info_swapped_) {
            info_swapped_ = true;
            apply_hero_details(pending_hero_details_);
        }
        if (info_fade_t_ >= 1.0f) {
            info_fade_t_ = 1.0f;
            info_fading_ = false;
        }
        if (info_fade_t_ < 0.5f) {
            const float k = info_fade_t_ / 0.5f;
            info_alpha = 1.0f - k;
            info_drift_y = -6.0f * k;
        } else {
            const float k = (info_fade_t_ - 0.5f) / 0.5f;
            info_alpha = k;
            info_drift_y = 6.0f * (1.0f - k);
        }
    }

    if (backdrop_->visible()) {
        backdrop_->set_blur_progress(scroll_p_);
        const float hero_fade = (1.0f - smoothstep01(0.0f, home_tokens::kHeroFadeEndP, scroll_p_)) * info_alpha;
        hero_->set_opacity(hero_fade);
        hero_->set_translation({0.0f, -scroll_p_ * home_tokens::kHeroDetailsShiftY + info_drift_y});
        hero_dots_->set_opacity(1.0f - smoothstep01(0.0f, home_tokens::kHeroFadeEndP, scroll_p_));
        const bool interactive = scroll_p_ < 0.45f;
        hero_play_->set_enabled(interactive);
        hero_next_->set_enabled(interactive);
    }
    header_blur_->set_opacity(scroll_p_);

    // Task 3: Single 5-minute auto-advance timer paused when scrolled, backgrounded, or dialog open
    const bool hero_active = hero_ready_ && hero_pool_.size() > 1 && scroll_p_ <= 0.01f &&
                             s_.router->nav().top() == this && ui.top_dialog() == nullptr && shown_;
    if (hero_active) {
        hero_idle_ms_ += static_cast<double>(dt) * 1000.0;
        if (hero_idle_ms_ >= home_tokens::HERO_AUTO_ADVANCE_MS) {
            advance_hero(1);
        }
    }

    // Task 6: Pointer edge-zone navigation (left/right 9%, dwell 350ms, lock 1000ms, never blocks TopBar/rows)
    int new_side = 0;
    if (hero_active && ui.pointer_active()) {
        const wnk::Point pt = ui.pointer_position();
        const float edge_w = 1920.0f * home_tokens::kEdgeZoneRatio;
        if (pt.y > 140.0f && pt.y < home_tokens::kHeroTopSpacer - 24.0f) {
            if (pt.x <= edge_w) new_side = -1;
            else if (pt.x >= 1920.0f - edge_w) new_side = 1;
        }
    }
    if (new_side != edge_side_) {
        edge_side_ = new_side;
        edge_dwell_ms_ = 0.0;
        edge_needs_rearm_ = false;
    } else if (edge_side_ != 0 && ui.now_ms() >= edge_lock_until_ms_) {
        if (!edge_needs_rearm_) {
            edge_dwell_ms_ += static_cast<double>(dt) * 1000.0;
            if (edge_dwell_ms_ >= home_tokens::kEdgeDwellMs) {
                advance_hero(edge_side_);
                edge_lock_until_ms_ = ui.now_ms() + home_tokens::kEdgeLockMs;
                edge_dwell_ms_ = 0.0;
            }
        }
    }
    if (edge_hint_) edge_hint_->set_side(edge_side_);
}

HomeScreen::Row &HomeScreen::row_for(const std::string &name, bool horizontal) {
    for (auto &r : rows_) if (r->name == name) return *r;
    auto row = std::make_unique<Row>();
    row->name = name;
    row->horizontal = horizontal;
    row->title = &rows_box_->add<Label>(name.empty() ? provider_ : name);
    row->title->set_bold(true).set_font_size(theme::kHeadline).set_color(home_tokens::kWhite);
    const wnk::Size cell = horizontal ? kStillCell : kPosterCell;
    row->rail = &rows_box_->add<CollectionView>(Axis::Horizontal, 1, cell, 28);
    row->rail->set_width(Dim::fill());
    row->rail->set_height(Dim::fixed(cell.h + 40));
    Row *raw = row.get();
    row->rail->on_activate = [this, raw](Ui &ui, size_t i) {
        if (i < raw->items.size()) s_.router->open_details(ui, provider_, raw->items[i]);
    };
    rows_.push_back(std::move(row));
    return *rows_.back();
}

void HomeScreen::rebuild_row(Row &row) {
    Row *raw = &row;
    row.rail->set_items(row.items.size(), [raw](Ui &, size_t i) {
        const auto &it = raw->items[i];
        auto card = std::make_unique<PosterCard>(it.name, it.poster_url, it.year > 0 ? std::to_string(it.year) : std::string());
        card->image_aspect = raw->horizontal ? 9.0f / 16.0f : 1.5f;
        return card;
    });
}

void HomeScreen::request_section(Ui &, int index) {
    const std::string provider = provider_;
    struct List {
        std::string name;
        bool horizontal = false;
        std::vector<runtime::SearchResult> items;
    };
    auto acc = std::make_shared<std::vector<List>>();
    auto empty = std::make_shared<bool>(false);
    const runtime::Provider *p = s_.plugins->provider(provider);
    nlohmann::json req = {{"op", "mainpage"}, {"provider", provider}, {"section", index}, {"page", 1}, {"limit", 60}};
    if (p && p->main_page_timeout_ms > 0) req["timeout"] = (p->main_page_timeout_ms + 999) / 1000;
    auto id = std::make_shared<runtime::RuntimeClient::RequestId>(0);
    *id = s_.runtime->request(
        req,
        [acc, empty](const nlohmann::json &e) {
            const std::string ev = e.value("event", "");
            if (ev == "empty" || ev == "unsupported") {
                *empty = true;
            } else if (ev == "section") {
                List l;
                l.name = e.value("name", "");
                l.horizontal = e.contains("horizontal") && e["horizontal"].is_boolean() && e["horizontal"].get<bool>();
                acc->push_back(std::move(l));
            } else if (ev == "result") {
                if (acc->empty()) acc->emplace_back();
                acc->back().items.push_back(runtime::parse_search_result(e));
            }
        },
        core::guarded(life_.weak(), [this, acc, empty, provider, index, id](bool ok, const std::string &error) {
            requests_.erase(std::remove(requests_.begin(), requests_.end(), *id), requests_.end());
            if (provider != provider_) return;
            size_t items = 0;
            for (const List &l : *acc) items += l.items.size();
            if (!ok && items == 0) {
                if (*empty) WNK_LOGI(kCat, "home: section %d empty", index);
                else if (error == runtime::kCancelledByApp) WNK_LOGD(kCat, "home: section %d cancelled", index);
                else WNK_LOGW(kCat, "home: section %d failed: %s", index, error.c_str());
            }
            if (items > 0 && !first_row_logged_) {
                first_row_logged_ = true;
                if (Ui *u = this->ui()) {
                    WNK_LOGI(kCat, "home: first row after %.0f ms", u->now_ms() - requested_ms_);
                }
            }
            for (List &l : *acc) {
                if (l.items.empty()) continue;
                Row &row = row_for(l.name, l.horizontal);
                for (auto &it : l.items) row.items.push_back(std::move(it));
                rebuild_row(row);
            }
            if (items > 0 && !hero_set_) pick_hero();
            maybe_finish_loading();
        }));
    if (*id != 0) requests_.push_back(*id);
}

void HomeScreen::pick_hero() {
    std::vector<runtime::SearchResult> all;
    std::set<std::string> seen;
    for (const auto &r : rows_) {
        for (const auto &it : r->items) {
            if (!it.url.empty() && seen.insert(it.url).second) all.push_back(it);
        }
    }
    if (all.empty()) return;
    std::shuffle(all.begin(), all.end(), rng_);
    if (all.size() > 7) all.resize(7);
    hero_pool_ = std::move(all);
    hero_index_ = 0;
    hero_set_ = true;
    load_hero_at(0);
}

void HomeScreen::advance_hero(int delta) {
    if (hero_pool_.size() <= 1) return;
    hero_idle_ms_ = 0.0;
    const size_t n = hero_pool_.size();
    hero_index_ = (hero_index_ + n + static_cast<size_t>(delta % static_cast<int>(n))) % n;
    load_hero_at(hero_index_);
}

void HomeScreen::prefetch_neighbors() {
    if (hero_pool_.size() <= 1) return;
    const size_t n = hero_pool_.size();
    const size_t prev_idx = (hero_index_ + n - 1) % n;
    const size_t next_idx = (hero_index_ + 1) % n;

    // Keep at most 3 hero entries (prev, current, next) in cache; release others
    std::set<std::string> keep = {hero_pool_[hero_index_].url, hero_pool_[prev_idx].url, hero_pool_[next_idx].url};
    for (auto it = hero_details_cache_.begin(); it != hero_details_cache_.end();) {
        if (!keep.count(it->first)) it = hero_details_cache_.erase(it);
        else ++it;
    }

    auto warm = [this](const runtime::SearchResult &it) {
        if (it.url.empty() || hero_details_cache_.count(it.url)) return;
        const std::string provider = provider_;
        auto details = std::make_shared<runtime::Details>();
        s_.runtime->request({{"op", "details"}, {"provider", provider}, {"url", it.url}, {"limit", 1}},
                            [details](const nlohmann::json &e) {
                                if (e.value("event", "") == "details") *details = runtime::parse_details(e);
                            },
                            core::guarded(life_.weak(), [this, it, details, provider](bool ok, const std::string &) {
                                if (provider != provider_ || !ok || details->name.empty()) return;
                                hero_details_cache_[it.url] = *details;
                                const std::string img = !details->background_url.empty() ? details->background_url
                                                                                       : details->poster_url;
                                if (!img.empty() && glass::images() != nullptr && !hero_img_tickets_.count(img)) {
                                    const uint64_t tk = glass::images()->request({img, 1920, 1080}, life_.weak(),
                                                                                 [this, img](wnk::image::ImageResult) {
                                                                                     hero_img_tickets_.erase(img);
                                                                                 });
                                    if (tk != 0) hero_img_tickets_[img] = tk;
                                }
                            }));
    };
    warm(hero_pool_[next_idx]);
    if (prev_idx != next_idx) warm(hero_pool_[prev_idx]);
}

void HomeScreen::load_hero_at(size_t index) {
    if (index >= hero_pool_.size()) return;
    hero_idle_ms_ = 0.0;
    const runtime::SearchResult item = hero_pool_[index];
    if (const auto it = hero_details_cache_.find(item.url); it != hero_details_cache_.end()) {
        hero_item_ = item;
        const bool was_done = hero_done_;
        hero_done_ = true;
        hero_ready_ = true;
        hero_dots_->set(hero_pool_.size(), index);
        show_hero(it->second, was_done);
        prefetch_neighbors();
        maybe_finish_loading();
        return;
    }

    const std::string provider = provider_;
    auto details = std::make_shared<runtime::Details>();
    s_.runtime->request({{"op", "details"}, {"provider", provider}, {"url", item.url}, {"limit", 1}},
                        [details](const nlohmann::json &e) {
                            if (e.value("event", "") == "details") *details = runtime::parse_details(e);
                        },
                        core::guarded(life_.weak(), [this, item, index, details, provider](bool ok, const std::string &) {
                            if (provider != provider_) return;
                            if (!ok || details->name.empty()) {
                                if (!hero_done_) {
                                    if (index + 1 < hero_pool_.size()) {
                                        hero_index_ = index + 1;
                                        load_hero_at(hero_index_);
                                        return;
                                    }
                                    hero_done_ = true;
                                    hero_ready_ = false;
                                    maybe_finish_loading();
                                }
                                return;
                            }
                            hero_details_cache_[item.url] = *details;
                            hero_item_ = item;
                            const bool was_done = hero_done_;
                            hero_done_ = true;
                            hero_ready_ = true;
                            hero_dots_->set(hero_pool_.size(), index);
                            WNK_LOGI(kCat, "timing: hero data ready (%s)", details->name.c_str());
                            show_hero(*details, was_done);
                            prefetch_neighbors();
                            maybe_finish_loading();
                        }));
}

void HomeScreen::set_banner(bool shown) {
    backdrop_->set_visible(shown);
    hero_->set_visible(shown);
    hero_dots_->set_visible(shown && hero_pool_.size() > 1);
    hero_spacer_->set_height(Dim::fixed(shown ? home_tokens::kHeroTopSpacer : kTopClear));
}

void HomeScreen::apply_hero_details(const runtime::Details &d) {
    hero_title_->set_text(d.name);
    std::string meta;
    auto add = [&meta](const std::string &s) {
        if (s.empty()) return;
        if (!meta.empty()) meta += "  ·  ";
        meta += s;
    };
    add(d.type);
    for (size_t i = 0; i < d.tags.size() && i < 2; ++i) add(d.tags[i]);
    if (d.year > 0) add(std::to_string(d.year));
    if (!d.score.empty() && d.score != "null") add("★ " + d.score);
    if (!d.content_rating.empty() && d.content_rating != "null") add(d.content_rating);
    hero_meta_->set_text(meta);
    hero_plot_->set_text(d.plot == "null" ? std::string() : d.plot);
    hero_tagline_->set_visible(false);
}

void HomeScreen::show_hero(const runtime::Details &d, bool animate_crossfade) {
    if (!loading_) set_banner(true);
    backdrop_->set_url(!d.background_url.empty() ? d.background_url : d.poster_url);
    if (animate_crossfade) {
        pending_hero_details_ = d;
        info_fading_ = true;
        info_fade_t_ = 0.0f;
        info_swapped_ = false;
    } else {
        apply_hero_details(d);
    }
}

void HomeScreen::open_provider_picker(Ui &ui) {
    static constexpr float kPanel = 1240, kGap = 12, kTileHeight = 60;
    static constexpr int kColumns = 3;
    static constexpr float kContent = GlassDialog::content_width(kPanel);
    static constexpr float kTileWidth = (kContent - kGap * (kColumns - 1)) / kColumns;
    auto dialog = std::make_unique<GlassDialog>("Choose a source", "The home page shows one source at a time.");
    GlassDialog *dlg = dialog.get();
    dlg->set_panel_width(kPanel);
    const auto valid = settings::preferred_providers(s_.plugins->providers(), settings::read_filters(*s_.settings), true);
    auto fill = std::make_shared<std::function<void(const std::set<std::string> &)>>();

    dlg->body().add<Label>("Types", TextRole::Small).set_color(theme::kTextSecondary);
    auto &chips = dlg->body().add<TypeChips>(0, [this, fill](Ui &, const std::set<std::string> &types) {
        settings::put_set(*s_.settings, settings::kHomeTypes, types);
        (*fill)(types);
    });
    chips.set_width(Dim::fixed(kContent));

    auto &heading = dlg->body().add<Label>("Sources", TextRole::Small);
    heading.set_color(theme::kTextSecondary);
    heading.set_padding({0, 14, 0, 0});
    auto &scroll = dlg->body().add<ScrollView>();
    scroll.set_width(Dim::fixed(kContent)).set_height(Dim::fixed(400));
    auto *grid = &scroll.add<Grid>(kColumns, kGap);
    auto choose = [this, dlg](const std::string &value) {
        return [this, dlg, value](Ui &ui) {
            const std::string name = value == kRandomProvider ? random_provider() : value;
            s_.settings->set(kHomeProvider, name.empty() ? std::string(kNoneProvider) : name);
            dlg->dismiss(ui);
            load(ui, chosen_provider());
        };
    };
    auto current = std::make_shared<View *>(nullptr);
    *fill = [this, grid, &heading, valid, choose, current](const std::set<std::string> &types) {
        grid->clear_children();
        *current = nullptr;
        auto tile = [&](const std::string &text, const std::string &icon, const std::string &value, bool chosen) {
            auto &b = grid->add<PillButton>(text, chosen ? "check" : icon, PillButton::Style::Glass, choose(value), kTileHeight);
            b.set_width(Dim::fixed(kTileWidth));
            if (chosen) *current = &b;
            return &b;
        };
        tile("None", "", kNoneProvider, provider_.empty());
        tile("Random", "refresh", kRandomProvider, false);
        const auto providers = settings::home_providers(valid, types);
        for (const auto &p : providers) tile(p.name, "", p.name, p.name == provider_)->name = "provider." + p.name;
        heading.set_text(providers.empty() ? "Sources · none for these types"
                                           : "Sources · " + std::to_string(providers.size()));
    };
    const auto types = settings::get_set(*s_.settings, settings::kHomeTypes, settings::default_chip_types());
    chips.set(valid, types);
    (*fill)(types);
    dlg->add_button("Close");
    ui.show_dialog(std::move(dialog));
    if (*current != nullptr) ui.focus(*current);
}

}  // namespace csweb::ui
