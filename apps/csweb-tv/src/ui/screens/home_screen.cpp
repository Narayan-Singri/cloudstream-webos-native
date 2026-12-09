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
#include "ui/widgets/hero_backdrop_service.hpp"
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

std::vector<uint8_t> make_up_chevron_rgba(int size) {
    std::vector<uint8_t> rgba(static_cast<size_t>(size) * size * 4, 0);
    const float cx = size * 0.5f;
    const float cy = size * 0.52f;
    const float arm = size * 0.24f;
    const float stroke = std::max(2.6f, size * 0.072f);
    auto seg_dist = [](float px, float py, float x0, float y0, float x1, float y1) {
        const float vx = x1 - x0, vy = y1 - y0;
        const float wx = px - x0, wy = py - y0;
        const float len2 = vx * vx + vy * vy;
        const float t = len2 > 0 ? std::clamp((wx * vx + wy * vy) / len2, 0.0f, 1.0f) : 0.0f;
        return std::hypot(px - (x0 + t * vx), py - (y0 + t * vy));
    };
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const float px = x + 0.5f, py = y + 0.5f;
            const float d1 = seg_dist(px, py, cx - arm, cy + arm * 0.45f, cx, cy - arm * 0.55f);
            const float d2 = seg_dist(px, py, cx, cy - arm * 0.55f, cx + arm, cy + arm * 0.45f);
            const float d = std::min(d1, d2) - stroke * 0.5f;
            const float cov = std::clamp(0.75f - d, 0.0f, 1.0f);
            if (cov <= 0.0f) continue;
            uint8_t *o = &rgba[(static_cast<size_t>(y) * size + x) * 4];
            o[0] = o[1] = o[2] = 255;
            o[3] = static_cast<uint8_t>(std::lround(cov * 255.0f));
        }
    }
    return rgba;
}

}  // namespace

// ====================================================================================================
// HeroBackdropLayer: fixed two-slot GPU cross-dissolve (first paint immediate, 900ms cross-fade)
// ====================================================================================================
class HeroBackdropLayer : public View {
 public:
    using FailedFn = std::function<void(const std::string &failed_url)>;

    explicit HeroBackdropLayer(FailedFn on_failed = {}) : on_failed_(std::move(on_failed)) {
        set_width(Dim::fill());
        set_height(Dim::fill());
    }

    ~HeroBackdropLayer() override {
        if (renderer_ != nullptr) {
            if (out_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(out_tex_);
            if (in_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(in_tex_);
            if (out_blur_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(out_blur_tex_);
            if (in_blur_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(in_blur_tex_);
        }
    }

    void set_target(const std::string &url, const std::vector<std::string> &keep_urls, double now_ms = 0.0) {
        if (url == curr_url_ && out_tex_ != wnk::render::kNoTexture) return;
        curr_url_ = url;
        invariant_warned_ = false;
        if (url.empty()) {
            HeroBackdropService::shared().set_target({}, keep_urls, now_ms);
            if (renderer_ != nullptr) {
                if (out_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(out_tex_);
                if (in_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(in_tex_);
                if (out_blur_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(out_blur_tex_);
                if (in_blur_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(in_blur_tex_);
            }
            out_tex_ = in_tex_ = out_blur_tex_ = in_blur_tex_ = wnk::render::kNoTexture;
            out_w_ = out_h_ = in_w_ = in_h_ = 0;
            in_rgba_.reset();
            in_blur_img_.reset();
            out_blur_img_.reset();
            in_ready_ = in_dirty_ = false;
            return;
        }
        HeroBackdropService::shared().set_target(
            url, keep_urls, now_ms,
            [this](const HeroBackdropService::Committed &c, bool animate) {
                if (c.token <= last_token_ && out_tex_ != wnk::render::kNoTexture && c.url == curr_url_) return;
                last_token_ = c.token;
                in_rgba_ = c.sharp;
                in_w_ = c.sharp->width;
                in_h_ = c.sharp->height;
                in_blur_img_ = c.blur;
                in_dirty_ = true;
                in_ready_ = true;
                cf_t_ = (!animate || out_tex_ == wnk::render::kNoTexture) ? 1.0f : 0.0f;
            },
            on_failed_);
    }

    void set_blur_progress(float p) { p_ = std::isfinite(p) ? std::clamp(p, 0.0f, 1.0f) : 0.0f; }
    bool is_settled() const { return HeroBackdropService::shared().is_settled(); }

 protected:
    void update(Ui &ui, float dt) override {
        HeroBackdropService::shared().tick(ui.now_ms());
        if (!in_ready_ || in_dirty_ || in_tex_ == wnk::render::kNoTexture) return;
        if (cf_t_ < 1.0f) {
            cf_t_ = std::min(1.0f, cf_t_ + dt / home_tokens::kHeroBackdropCrossfadeSec);
        }
        if (cf_t_ >= 1.0f) {
            if (renderer_ != nullptr) {
                if (out_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(out_tex_);
                if (out_blur_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(out_blur_tex_);
            }
            out_tex_ = in_tex_;
            out_w_ = in_w_;
            out_h_ = in_h_;
            out_blur_tex_ = in_blur_tex_;
            out_blur_img_ = in_blur_img_;
            in_tex_ = wnk::render::kNoTexture;
            in_blur_tex_ = wnk::render::kNoTexture;
            in_blur_img_.reset();
            in_ready_ = false;
        }
    }

    void draw_cover(wnk::render::Renderer &r, wnk::render::TextureId tex, int iw, int ih, const wnk::Rect &dst,
                    float alpha) {
        if (tex == wnk::render::kNoTexture || iw <= 0 || ih <= 0 || alpha <= 0.004f) return;
        const float ia = static_cast<float>(iw) / static_cast<float>(ih);
        const float fa = dst.w / std::max(1.0f, dst.h);
        wnk::Rect uv{0, 0, 1, 1};
        if (ia > fa) {
            uv.w = fa / ia;
            uv.x = (1.0f - uv.w) * 0.5f;
        } else {
            uv.h = ia / fa;
            uv.y = (1.0f - uv.h) * 0.5f;
        }
        r.draw_image(tex, dst, home_tokens::kWhite.with_alpha(alpha), uv);
    }

    void draw(Ui &ui) override {
        const wnk::Rect f = frame();
        auto &r = ui.renderer();
        if (curr_url_.empty()) {
            r.fill_rect(f, ui.fade(theme::kBackground));
            return;
        }
        if (in_dirty_ && in_rgba_) {
            if (renderer_ != nullptr) {
                if (in_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(in_tex_);
                if (in_blur_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(in_blur_tex_);
            }
            renderer_ = &r;
            in_tex_ = r.create_texture(in_w_, in_h_, in_rgba_->pixels.data());
            in_rgba_.reset();
            if (in_blur_img_ && in_blur_img_->width > 0) {
                in_blur_tex_ = r.create_texture(in_blur_img_->width, in_blur_img_->height, in_blur_img_->rgba.data());
            } else {
                in_blur_tex_ = wnk::render::kNoTexture;
            }
            in_dirty_ = false;
            if (out_tex_ == wnk::render::kNoTexture || cf_t_ >= 1.0f) {
                if (out_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(out_tex_);
                if (out_blur_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(out_blur_tex_);
                out_tex_ = in_tex_;
                out_w_ = in_w_;
                out_h_ = in_h_;
                out_blur_tex_ = in_blur_tex_;
                out_blur_img_ = in_blur_img_;
                in_tex_ = wnk::render::kNoTexture;
                in_blur_tex_ = wnk::render::kNoTexture;
                in_blur_img_.reset();
                in_ready_ = false;
                cf_t_ = 1.0f;
            }
        }

        const float cf = (in_ready_ && in_tex_ != wnk::render::kNoTexture) ? smoothstep01(0.0f, 1.0f, cf_t_) : 0.0f;
        if (out_tex_ == wnk::render::kNoTexture) {
            r.fill_rect(f, ui.fade(theme::kBackground));
        } else {
            draw_cover(r, out_tex_, out_w_, out_h_, f, ui.alpha());
        }
        if (in_ready_ && in_tex_ != wnk::render::kNoTexture) {
            draw_cover(r, in_tex_, in_w_, in_h_, f, ui.alpha() * cf);
        }

        if (p_ <= 0.001f && HeroBackdropService::shared().is_settled() &&
            out_tex_ == wnk::render::kNoTexture && in_tex_ == wnk::render::kNoTexture && !invariant_warned_) {
            invariant_warned_ = true;
            WNK_LOGW(kCat, "hero invariant failed: p=0 with no sharp texture for %s", curr_url_.c_str());
        }

        if (p_ > 0.005f) {
            const float os = home_tokens::kHeroBlurOverscan;
            const wnk::Rect bd{f.x - f.w * (os - 1.0f) * 0.5f, f.y - f.h * (os - 1.0f) * 0.5f, f.w * os, f.h * os};
            if (out_blur_tex_ != wnk::render::kNoTexture) {
                r.draw_image(out_blur_tex_, bd, ui.fade(home_tokens::kWhite.with_alpha(p_ * (1.0f - cf))));
            }
            if (in_ready_ && in_blur_tex_ != wnk::render::kNoTexture) {
                r.draw_image(in_blur_tex_, bd, ui.fade(home_tokens::kWhite.with_alpha(p_ * cf)));
            }
        }

        const float scrim_k = 1.0f - p_ * 0.45f;
        const wnk::render::Color black = theme::Color::hex(0x000000FF);
        draw_ramp(ui, {f.x, f.y, f.w * 0.58f, f.h}, black, 0.58f * scrim_k, 0.0f, true);
        const float bh = f.h * 0.52f;
        draw_ramp(ui, {f.x, f.y + f.h - bh, f.w, bh}, black, 0.0f, 0.72f * scrim_k, false);

        // Atomic glass publish: matches the active/committed blurred image so NavBar/buttons never lag.
        const auto &pub_img = (in_ready_ && cf > 0.35f && in_blur_img_) ? in_blur_img_ : out_blur_img_;
        if (pub_img && pub_img->width > 0) {
            glass::publish(ui, {pub_img, f, 0.35f, 0.45f, 0.25f, false});
        }
    }

 private:
    FailedFn on_failed_;
    std::string curr_url_;
    uint64_t last_token_ = 0;
    std::shared_ptr<const wnk::image::ImageRGBA> in_rgba_;
    std::shared_ptr<const glass::Blurred> in_blur_img_;
    std::shared_ptr<const glass::Blurred> out_blur_img_;
    int out_w_ = 0, out_h_ = 0, in_w_ = 0, in_h_ = 0;
    bool in_ready_ = false, in_dirty_ = false, invariant_warned_ = false;
    float cf_t_ = 1.0f;

    wnk::render::Renderer *renderer_ = nullptr;
    wnk::render::TextureId out_tex_ = wnk::render::kNoTexture;
    wnk::render::TextureId in_tex_ = wnk::render::kNoTexture;
    wnk::render::TextureId out_blur_tex_ = wnk::render::kNoTexture;
    wnk::render::TextureId in_blur_tex_ = wnk::render::kNoTexture;
    float p_ = 0.0f;
};

// ====================================================================================================
// HeroDots: single-line pagination dots (10px, 45% inactive, elongated solid white active)
// ====================================================================================================
class HeroDots : public View {
 public:
    HeroDots() { set_focusable(false); }
    void set(size_t count, size_t active) {
        count_ = std::min<size_t>(count, 7);
        active_ = count_ > 0 ? (active % count_) : 0;
        invalidate();
    }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size) override {
        if (count_ <= 1) return {0, 0};
        return {static_cast<float>(count_ - 1) * 22.0f + 36.0f, 14.0f};
    }

    void draw(Ui &ui) override {
        if (count_ <= 1) return;
        auto &r = ui.renderer();
        const wnk::Rect f = frame();
        const float dot_h = 10.0f;
        const float active_w = 34.0f;
        const float gap = 12.0f;
        const float total_w = active_w + static_cast<float>(count_ - 1) * dot_h + static_cast<float>(count_ - 1) * gap;
        float x = f.x + (f.w - total_w) * 0.5f;
        const float y = f.y + (f.h - dot_h) * 0.5f;
        const wnk::render::Color inactive_col = theme::Color::hex(0xFFFFFF73);
        for (size_t i = 0; i < count_; ++i) {
            const bool act = (i == active_);
            const float w = act ? active_w : dot_h;
            r.fill_rect({x, y, w, dot_h}, ui.fade(act ? home_tokens::kDotActive : inactive_col), dot_h * 0.5f);
            x += w + gap;
        }
    }

 private:
    size_t count_ = 0, active_ = 0;
};

// ====================================================================================================
// RowHeader: title (left) + centered HeroDots (first visible row only) + optional right button
// ====================================================================================================
class RowHeader : public View {
 public:
    explicit RowHeader(std::string title) {
        set_width(Dim::fill());
        title_ = &add<Label>(std::move(title));
        title_->set_bold(true).set_font_size(theme::kHeadline).set_color(home_tokens::kWhite);
    }

    Label &title() { return *title_; }
    void set_right(View *v) { right_ = v; }
    void set_dots(HeroDots *dots) { dots_ = dots; }

 protected:
    wnk::Size measure_content(Ui &ui, wnk::Size available) override {
        const wnk::Size ts = title_->measure(ui, available);
        float h = ts.h;
        if (right_ && right_->visible()) h = std::max(h, right_->measure(ui, available).h);
        if (dots_ && dots_->visible()) h = std::max(h, dots_->measure(ui, available).h);
        return {available.w, h};
    }

    void layout_content(Ui &ui, const wnk::Rect &c) override {
        const wnk::Size ts = title_->measure(ui, {c.w, c.h});
        title_->layout(ui, {c.x, c.y + (c.h - ts.h) * 0.5f, ts.w, ts.h});
        if (right_ && right_->visible()) {
            const wnk::Size rs = right_->measure(ui, {c.w, c.h});
            right_->layout(ui, {c.x + c.w - rs.w, c.y + (c.h - rs.h) * 0.5f, rs.w, rs.h});
        }
        if (dots_ && dots_->visible()) {
            const wnk::Size ds = dots_->measure(ui, {c.w, c.h});
            dots_->layout(ui, {c.x + (c.w - ds.w) * 0.5f, c.y + (c.h - ds.h) * 0.5f, ds.w, ds.h});
        }
    }

 private:
    Label *title_ = nullptr;
    View *right_ = nullptr;
    HeroDots *dots_ = nullptr;
};

// ====================================================================================================
// HomeRail: horizontal CollectionView with 1-tile-at-a-time pointer edge-zone stepping
// ====================================================================================================
class HomeRail : public CollectionView {
 public:
    HomeRail(wnk::Size cell, float spacing = 28.0f) : CollectionView(Axis::Horizontal, 1, cell, spacing) {}

 protected:
    void update(Ui &ui, float dt) override {
        CollectionView::update(ui, dt);
        if (count() <= 1 || !visible() || ui.top_dialog() != nullptr) {
            hover_side_ = 0;
            dwell_ms_ = 0.0;
            return;
        }
        int new_side = 0;
        if (ui.pointer_active()) {
            const wnk::Rect sr = screen_rect();
            const wnk::Point pt = ui.pointer_position();
            if (pt.y >= sr.y && pt.y <= sr.y + sr.h && pt.x >= sr.x && pt.x <= sr.x + sr.w) {
                const float edge_w = 1920.0f * home_tokens::kRowEdgeZoneRatio;
                if (pt.x <= edge_w && step_idx_ > 0) new_side = -1;
                else if (pt.x >= 1920.0f - edge_w && step_idx_ + 1 < count()) new_side = 1;
            }
        }
        if (is_ancestor_of(ui.focused()) || ui.is_focused(this)) {
            step_idx_ = focused_index();
        }
        if (new_side != hover_side_) {
            hover_side_ = new_side;
            dwell_ms_ = 0.0;
            stepped_once_ = false;
        } else if (hover_side_ != 0) {
            if (std::fabs(scroll_position() - scroll_target()) > 6.0f) return;
            dwell_ms_ += static_cast<double>(dt) * 1000.0;
            const double wait = stepped_once_ ? home_tokens::kRowEdgeStepMs : home_tokens::kRowEdgeDwellMs;
            if (dwell_ms_ >= wait) {
                dwell_ms_ = 0.0;
                stepped_once_ = true;
                if (hover_side_ < 0 && step_idx_ > 0) --step_idx_;
                else if (hover_side_ > 0 && step_idx_ + 1 < count()) ++step_idx_;
                if (is_ancestor_of(ui.focused()) || ui.is_focused(this)) {
                    focus_index(ui, step_idx_);
                } else {
                    scroll_to_index(step_idx_, true);
                }
            }
        }
    }

    void draw_over(Ui &ui) override {
        CollectionView::draw_over(ui);
        if (hover_side_ == 0) return;
        const wnk::Rect f = frame();
        auto &r = ui.renderer();
        const float btn = 52.0f;
        const float x = (hover_side_ < 0) ? (f.x + 20.0f) : (f.x + f.w - 20.0f - btn);
        const float y = f.y + (f.h - btn) * 0.5f - 24.0f;
        r.fill_rect({x, y, btn, btn}, ui.fade(theme::Color::hex(0xD8DCE244)), btn * 0.5f);
        r.stroke_rect({x, y, btn, btn}, ui.fade(theme::Color::hex(0xFFFFFF66)), 1.5f, btn * 0.5f);
        const wnk::render::TextStyle ts{ui.theme().bold, 26.0f, ui.fade(home_tokens::kWhite)};
        const char *glyph = (hover_side_ < 0) ? "<" : ">";
        const float gw = r.measure_text(ts, glyph);
        r.draw_text(ts, {x + (btn - gw) * 0.5f, y + (btn - r.line_height(ts)) * 0.5f + r.ascent(ts)}, glyph);
    }

 private:
    int hover_side_ = 0;
    double dwell_ms_ = 0.0;
    bool stepped_once_ = false;
    size_t step_idx_ = 0;
};

// ====================================================================================================
// GoUpButton: manual "Go Up?" chevron + label at end of page content (no background, no timer)
// ====================================================================================================
class GoUpButton : public Button {
 public:
    explicit GoUpButton(ClickHandler on_click) : Button("", std::move(on_click)) {
        set_focus_ring(false);
        set_padding({});
        set_align(Align::Center, Align::Start);
        accessible_label = "Go Up?";
    }

    ~GoUpButton() override {
        if (renderer_ != nullptr && chev_tex_ != wnk::render::kNoTexture) {
            renderer_->destroy_texture(chev_tex_);
        }
    }

 protected:
    wnk::Size measure_content(Ui &ui, wnk::Size) override {
        const wnk::render::TextStyle ts{ui.theme().bold, 26.0f, home_tokens::kWhite};
        const float tw = ui.renderer().measure_text(ts, "Go Up?");
        return {std::max(140.0f, tw + 24.0f), 92.0f};
    }

    void update(Ui &ui, float dt) override {
        Button::update(ui, dt);
        focus_t_.target = ui.is_focused(this) ? 1.0f : 0.0f;
        focus_t_.step(dt);
    }

    void draw(Ui &ui) override {
        auto &r = ui.renderer();
        if (renderer_ != &r || chev_tex_ == wnk::render::kNoTexture) {
            if (renderer_ != nullptr && chev_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(chev_tex_);
            renderer_ = &r;
            const auto rgba = make_up_chevron_rgba(64);
            chev_tex_ = r.create_texture(64, 64, rgba.data());
        }
        const float t = std::clamp(focus_t_.value, 0.0f, 1.0f);
        const float scale = 1.0f + 0.10f * t;
        const float lift = -5.0f * t;
        const float alpha = 0.45f + 0.55f * t;
        const wnk::Rect f = frame();
        const float cx = f.x + f.w * 0.5f;
        const float cy = f.y + f.h * 0.34f + lift;
        const float sz = 44.0f * scale;

        if (t > 0.02f && chev_tex_ != wnk::render::kNoTexture) {
            r.draw_image(chev_tex_, {cx - sz * 0.5f, cy - sz * 0.5f + 4.0f, sz, sz},
                         ui.fade(theme::Color::hex(0x00000080).with_alpha(0.5f * t)));
        }
        if (chev_tex_ != wnk::render::kNoTexture) {
            r.draw_image(chev_tex_, {cx - sz * 0.5f, cy - sz * 0.5f, sz, sz},
                         ui.fade(home_tokens::kWhite.with_alpha(alpha)));
        }
        const wnk::render::TextStyle ts{ui.theme().bold, 26.0f * scale,
                                        ui.fade(home_tokens::kWhite.with_alpha(alpha))};
        const float tw = r.measure_text(ts, "Go Up?");
        r.draw_text(ts, {cx - tw * 0.5f, f.y + 62.0f + lift + r.ascent(ts)}, "Go Up?");
    }

 private:
    Smoothed focus_t_{0.0f, 0.0f, 13.0f, 0.0f};
    wnk::render::Renderer *renderer_ = nullptr;
    wnk::render::TextureId chev_tex_ = wnk::render::kNoTexture;
};

// ====================================================================================================
// HeaderBlurBand & EdgeHintOverlay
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
    WNK_LOGI(kCat, "build stamp: CSWeb TV %s (%s %s)", CSWEB_VERSION, __DATE__, __TIME__);

    backdrop_ = &add<HeroBackdropLayer>([this](const std::string &) {
        if (hero_pool_.size() > 1) advance_hero(1);
    });
    backdrop_->set_visible(false);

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
    content_->set_padding({theme::kSafeX, 0, theme::kSafeX, 80});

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

    resume_header_ = &content_->add<RowHeader>("Continue Watching");
    auto &clear_resume = resume_header_->add<PillButton>("Clear history", "trash", PillButton::Style::Glass,
                                                        [this](Ui &ui) {
        confirm_clear_watch_history(ui, s_, [this](Ui &u) {
            u.focus(backdrop_->visible() ? static_cast<View *>(hero_play_) : static_cast<View *>(top_->current_tab()));
        });
    }, 56);
    clear_resume.set_frosted(true);
    clear_resume.set_glow_enabled(false);
    clear_resume.name = "home.resume.clear";
    resume_header_->set_right(&clear_resume);

    resume_rail_ = &content_->add<HomeRail>(kStillCell, 28);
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

    because_header_ = &content_->add<RowHeader>("");
    because_header_->set_visible(false);
    because_rail_ = &content_->add<HomeRail>(kPosterCell, 28);
    because_rail_->set_width(Dim::fill());
    because_rail_->set_height(Dim::fixed(kPosterCell.h + 40));
    because_rail_->set_visible(false);
    because_rail_->name = "home.because";
    because_rail_->on_activate = [this](Ui &ui, size_t i) {
        if (i < because_items_.size()) s_.router->open_details(ui, because_provider_, because_items_[i]);
    };

    rows_box_ = &content_->add<Column>(26);
    rows_box_->set_visible(false);

    go_up_ = &content_->add<GoUpButton>([this](Ui &ui) { scroll_back_to_top(ui); });
    go_up_->name = "home.go_up";
    go_up_->set_visible(false);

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

    hero_dots_owned_ = std::make_unique<HeroDots>();
    hero_dots_ = hero_dots_owned_.get();
    hero_dots_->set_visible(false);

    edge_hint_ = &add<EdgeHintOverlay>();

    header_blur_ = &add<HeaderBlurBand>();
    header_blur_->set_opacity(0.0f);

    top_ = &add<TopBar>(*s_.router, app::Router::Tab::Home);
    top_->follow(scroll_);
    provider_button_ = &top_->right().add<PillButton>("Source", "chevron-down", PillButton::Style::Glass,
                                                     [this](Ui &ui) { open_provider_picker(ui); }, 60);
    provider_button_->name = "home.provider";
    provider_button_->set_panel_frost(true);

    library_sub_ = s_.library->changed.subscribe([this] { rebuild_resume(); });
    profile_sub_ = s_.profile_changed.subscribe([this] {
        Ui *u = this->ui();
        if (u == nullptr) return;
        const int cur_prof = s_.profiles.selected();
        if (cur_prof != last_profile_key_) {
            last_profile_key_ = cur_prof;
            provider_.clear();
            because_key_.clear();
        }
        rebuild_resume();
        refresh(*u);
        if (s_.router->nav().top() == this) focus_initial(*u);
    });
    last_profile_key_ = s_.profiles.selected();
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
    else if (state_button_ && state_button_->visible()) ui.focus(state_button_);
    else if (top_) ui.focus(top_->current_tab());
}

void HomeScreen::on_show(Ui &ui) {
    Screen::on_show(ui);
    if (!shown_) ui.focus(top_->current_tab());
    shown_ = true;
    HeroBackdropService::shared().check_invariant(ui.now_ms(), "on-show");
    refresh(ui);
    if (ui.top_dialog() == nullptr && (ui.focused() == nullptr || !is_ancestor_of(ui.focused()))) {
        WNK_LOGW(kCat, "home: recovered focus on on_show");
        focus_initial(ui);
    }
}

void HomeScreen::on_hide(Ui &ui) {
    hero_idle_ms_ = 0.0;
    edge_side_ = 0;
    edge_dwell_ms_ = 0.0;
    if (edge_hint_) edge_hint_->set_side(0);
    Screen::on_hide(ui);
}

void HomeScreen::sync_dots_header() {
    if (!hero_dots_) return;
    RowHeader *target = nullptr;
    if (resume_header_ && resume_header_->visible()) target = resume_header_;
    else if (because_header_ && because_header_->visible()) target = because_header_;
    else if (rows_box_ && rows_box_->visible() && !rows_.empty()) target = rows_.front()->header;

    if (hero_dots_->parent() == target) return;
    if (hero_dots_->parent() != nullptr) {
        if (auto *old_h = dynamic_cast<RowHeader *>(hero_dots_->parent())) old_h->set_dots(nullptr);
        auto taken = hero_dots_->parent()->take_child(hero_dots_);
        hero_dots_owned_.reset(static_cast<HeroDots *>(taken.release()));
    }
    if (target != nullptr && hero_dots_owned_) {
        target->add_child(std::move(hero_dots_owned_));
        target->set_dots(hero_dots_);
    }
}

std::vector<HomeRail *> HomeScreen::visible_rails() const {
    std::vector<HomeRail *> out;
    if (resume_rail_ && resume_rail_->visible()) out.push_back(resume_rail_);
    if (because_rail_ && because_rail_->visible()) out.push_back(because_rail_);
    for (const auto &r : rows_) {
        if (r->rail && r->rail->visible()) out.push_back(r->rail);
    }
    return out;
}

void HomeScreen::scroll_back_to_top(Ui &ui) {
    scroll_->scroll_to(0.0f, true);
    if (hero_->visible() && hero_play_) {
        hero_play_->set_enabled(true);
        hero_next_->set_enabled(true);
        ui.focus(hero_play_);
    } else if (top_) {
        ui.focus(top_->current_tab());
    }
}

bool HomeScreen::step_row(Ui &ui, int delta) {
    const auto rails = visible_rails();
    if (rails.empty()) return false;
    View *f = ui.focused();
    int cur = -1;
    for (size_t i = 0; i < rails.size(); ++i) {
        if (f != nullptr && (f == rails[i] || rails[i]->is_ancestor_of(f))) {
            cur = static_cast<int>(i);
            break;
        }
    }
    if (delta > 0) {
        if (cur < 0) {
            ui.focus(rails[0]);
            return true;
        }
        if (cur + 1 < static_cast<int>(rails.size())) {
            ui.focus(rails[static_cast<size_t>(cur + 1)]);
            return true;
        }
        if (go_up_ && go_up_->visible()) {
            ui.focus(go_up_);
            return true;
        }
        return false;
    }
    if (f == go_up_) {
        ui.focus(rails.back());
        return true;
    }
    if (cur == 0) {
        scroll_back_to_top(ui);
        return true;
    }
    if (cur > 0) {
        ui.focus(rails[static_cast<size_t>(cur - 1)]);
        return true;
    }
    return false;
}

bool HomeScreen::on_wheel(Ui &ui, float notches) {
    if (ui.top_dialog() != nullptr) return false;
    wheel_accum_ += notches;
    if (std::fabs(wheel_accum_) < 0.5f) return true;
    if (ui.now_ms() - last_wheel_step_ms_ < home_tokens::kWheelCooldownMs) {
        wheel_accum_ = 0.0f;
        return true;
    }
    const int delta = (wheel_accum_ < 0.0f) ? 1 : -1;
    wheel_accum_ = 0.0f;
    last_wheel_step_ms_ = ui.now_ms();
    step_row(ui, delta);
    return true;
}

bool HomeScreen::on_action(Ui &ui, const wnk::input::ActionEvent &e) {
    if (e.phase == wnk::input::Phase::Release) return false;
    using wnk::input::Action;

    View *f = ui.focused();
    if (f == nullptr && ui.top_dialog() == nullptr) {
        WNK_LOGW(kCat, "home: recovered null focus on key action=%d", static_cast<int>(e.action));
        focus_initial(ui);
        return true;
    }
    if (f == hero_play_ && e.action == Action::Left) {
        advance_hero(-1);
        return true;
    }
    if (f == hero_next_ && e.action == Action::Right) {
        advance_hero(1);
        return true;
    }

    const auto rails = visible_rails();
    if (!rails.empty() && f != nullptr) {
        if (e.action == Action::Up && (f == rails.front() || rails.front()->is_ancestor_of(f)) && hero_->visible()) {
            scroll_back_to_top(ui);
            return true;
        }
        if (e.action == Action::Down && (f == rails.back() || rails.back()->is_ancestor_of(f)) &&
            go_up_ && go_up_->visible()) {
            ui.focus(go_up_);
            return true;
        }
        if (e.action == Action::Up && f == go_up_) {
            ui.focus(rails.back());
            return true;
        }
    }
    return false;
}

void HomeScreen::update_because() {
    if (resume_.empty()) {
        because_key_.clear();
        because_items_.clear();
        because_header_->set_visible(false);
        because_rail_->set_visible(false);
        sync_dots_header();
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
                            because_header_->title().set_text("Because you watched " + show.name);
                            because_header_->set_visible(any && !loading_);
                            because_rail_->set_visible(any && !loading_);
                            because_rail_->set_items(because_items_.size(), [this](Ui &, size_t i) {
                                const auto &it = because_items_[i];
                                auto card = std::make_unique<PosterCard>(it.name, it.poster_url,
                                                                   it.year > 0 ? std::to_string(it.year) : std::string());
                                card->image_aspect = 1.5f;
                                return card;
                            });
                            sync_dots_header();
                            update_because();
                        }));
}

void HomeScreen::rebuild_resume() {
    resume_ = s_.library->get().resume_list();
    update_because();
    resume_header_->set_visible(!resume_.empty() && !loading_);
    resume_rail_->set_visible(!resume_.empty() && !loading_);
    resume_rail_->set_items(resume_.size(), [this](Ui &, size_t i) {
        const auto &r = resume_[i];
        auto card = std::make_unique<PosterCard>(r.show.name, r.show.poster_url, r.episode.name);
        card->image_aspect = 9.0f / 16.0f;
        return card;
    });
    sync_dots_header();
}

void HomeScreen::cancel_requests() {
    for (auto id : requests_) s_.runtime->cancel(id);
    requests_.clear();
    pending_.clear();
    ++hero_req_token_;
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
        resume_header_->set_visible(false);
        resume_rail_->set_visible(false);
        because_header_->set_visible(false);
        because_rail_->set_visible(false);
        go_up_->set_visible(false);
    } else {
        resume_header_->set_visible(!resume_.empty());
        resume_rail_->set_visible(!resume_.empty());
        because_header_->set_visible(!because_items_.empty() && !resume_.empty());
        because_rail_->set_visible(!because_items_.empty() && !resume_.empty());
        go_up_->set_visible(!visible_rails().empty());
        sync_dots_header();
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
    go_up_->set_visible(!visible_rails().empty());
    set_banner(hero_ready_);
    sync_dots_header();
    if (!hero_ready_) ready_ = true;
    if (hero_ready_ && ui() != nullptr && s_.router->nav().top() == this && ui()->top_dialog() == nullptr) {
        View *f = ui()->focused();
        if (f == nullptr || f == top_->current_tab() || f == state_button_) {
            focus_initial(*ui());
        }
    }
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
    if (scroll_) scroll_->scroll_to(0.0f, true);
    scroll_p_ = 0.0f;
    was_p_zero_ = true;
    wheel_accum_ = 0.0f;
    last_wheel_step_ms_ = 0.0;
    edge_side_ = 0;
    edge_dwell_ms_ = 0.0;
    edge_lock_until_ms_ = 0.0;
    if (edge_hint_) edge_hint_->set_side(0);
    info_fading_ = false;
    info_fade_t_ = 1.0f;
    info_swapped_ = false;
    rows_.clear();
    if (hero_dots_ && hero_dots_->parent() != nullptr && rows_box_->is_ancestor_of(hero_dots_->parent())) {
        if (auto *old_h = dynamic_cast<RowHeader *>(hero_dots_->parent())) old_h->set_dots(nullptr);
        auto taken = hero_dots_->parent()->take_child(hero_dots_);
        hero_dots_owned_.reset(static_cast<HeroDots *>(taken.release()));
    }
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
    backdrop_->set_target({}, {}, ui.now_ms());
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

    const float sy = scroll_ ? scroll_->scroll_offset().y : 0.0f;
    const float raw_p = std::clamp(sy / home_tokens::kScrollBlurDistance, 0.0f, 1.0f);
    scroll_p_ = smoothstep01(0.0f, 1.0f, raw_p);

    float info_alpha = 1.0f;
    float info_drift_y = 0.0f;
    if (info_fading_) {
        info_fade_t_ += dt / home_tokens::kHeroInfoCrossfadeSec;
        if (info_fade_t_ >= 0.45f && !info_swapped_) {
            info_swapped_ = true;
            apply_hero_details(pending_hero_details_);
        }
        if (info_fade_t_ >= 1.0f) {
            info_fade_t_ = 1.0f;
            info_fading_ = false;
        }
        if (info_fade_t_ < 0.45f) {
            const float k = info_fade_t_ / 0.45f;
            info_alpha = 1.0f - k;
            info_drift_y = -6.0f * k;
        } else {
            const float k = (info_fade_t_ - 0.45f) / 0.55f;
            info_alpha = k;
            info_drift_y = 6.0f * (1.0f - k);
        }
    }

    if (backdrop_->visible()) {
        backdrop_->set_blur_progress(scroll_p_);
        const bool p_zero = scroll_p_ <= 0.001f;
        if (p_zero && !was_p_zero_) {
            HeroBackdropService::shared().check_invariant(ui.now_ms(), "return-p0");
        }
        was_p_zero_ = p_zero;
        const float scroll_fade = 1.0f - smoothstep01(0.0f, home_tokens::kHeroFadeEndP, scroll_p_);
        hero_->set_opacity(scroll_fade * info_alpha);
        hero_->set_translation({0.0f, -scroll_p_ * home_tokens::kHeroDetailsShiftY + info_drift_y});
        hero_dots_->set_opacity(scroll_fade);
        const bool interactive = scroll_p_ < 0.45f;
        hero_play_->set_enabled(interactive);
        hero_next_->set_enabled(interactive);
    }
    header_blur_->set_opacity(scroll_p_);

    const bool hero_active = hero_ready_ && hero_pool_.size() > 1 && scroll_p_ <= 0.01f &&
                             s_.router->nav().top() == this && ui.top_dialog() == nullptr && shown_;
    if (hero_active) {
        hero_idle_ms_ += static_cast<double>(dt) * 1000.0;
        if (hero_idle_ms_ >= home_tokens::HERO_AUTO_ADVANCE_MS) {
            advance_hero(1);
        }
    }

    int new_side = 0;
    if (hero_active && ui.pointer_active()) {
        const wnk::Point pt = ui.pointer_position();
        const float edge_w = 1920.0f * home_tokens::kRowEdgeZoneRatio;
        if (pt.y > 140.0f && pt.y < home_tokens::kHeroTopSpacer - 24.0f) {
            if (pt.x <= edge_w) new_side = -1;
            else if (pt.x >= 1920.0f - edge_w) new_side = 1;
        }
    }
    if (new_side != edge_side_) {
        edge_side_ = new_side;
        edge_dwell_ms_ = 0.0;
    } else if (edge_side_ != 0 && ui.now_ms() >= edge_lock_until_ms_) {
        edge_dwell_ms_ += static_cast<double>(dt) * 1000.0;
        if (edge_dwell_ms_ >= home_tokens::kEdgeDwellMs) {
            advance_hero(edge_side_);
            edge_lock_until_ms_ = ui.now_ms() + home_tokens::kEdgeLockMs;
            edge_dwell_ms_ = 0.0;
        }
    }
    if (edge_hint_) edge_hint_->set_side(edge_side_);
}

HomeScreen::Row &HomeScreen::row_for(const std::string &name, bool horizontal) {
    for (auto &r : rows_) if (r->name == name) return *r;
    auto row = std::make_unique<Row>();
    row->name = name;
    row->horizontal = horizontal;
    row->header = &rows_box_->add<RowHeader>(name.empty() ? provider_ : name);
    const wnk::Size cell = horizontal ? kStillCell : kPosterCell;
    row->rail = &rows_box_->add<HomeRail>(cell, 28);
    row->rail->set_width(Dim::fill());
    row->rail->set_height(Dim::fixed(cell.h + 40));
    Row *raw = row.get();
    row->rail->on_activate = [this, raw](Ui &ui, size_t i) {
        if (i < raw->items.size()) s_.router->open_details(ui, provider_, raw->items[i]);
    };
    rows_.push_back(std::move(row));
    sync_dots_header();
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
                                if (!img.empty()) {
                                    HeroBackdropService::shared().prefetch(img, ui() ? ui()->now_ms() : 0.0);
                                }
                            }));
    };
    warm(hero_pool_[next_idx]);
    if (prev_idx != next_idx) warm(hero_pool_[prev_idx]);
}

void HomeScreen::load_hero_at(size_t index) {
    if (index >= hero_pool_.size()) return;
    hero_idle_ms_ = 0.0;
    const uint64_t req_tok = ++hero_req_token_;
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
                        core::guarded(life_.weak(), [this, item, index, details, provider, req_tok](bool ok, const std::string &) {
                            if (provider != provider_ || req_tok != hero_req_token_) return;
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
    sync_dots_header();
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
    const double now = ui() ? ui()->now_ms() : 0.0;
    const std::string url = !d.background_url.empty() ? d.background_url : d.poster_url;
    std::vector<std::string> keep;
    if (!url.empty()) keep.push_back(url);
    if (hero_pool_.size() > 1) {
        const size_t n = hero_pool_.size();
        for (size_t idx : {(hero_index_ + n - 1) % n, (hero_index_ + 1) % n}) {
            if (auto it = hero_details_cache_.find(hero_pool_[idx].url); it != hero_details_cache_.end()) {
                const std::string &u = !it->second.background_url.empty() ? it->second.background_url
                                                                          : it->second.poster_url;
                if (!u.empty()) keep.push_back(u);
            }
        }
    }
    backdrop_->set_target(url, keep, now);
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
    chips.set_outline_style(true);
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
            b.set_outline_style(true);
            b.set_selected(chosen);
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
    dlg->add_outline_button("Close");
    ui.show_dialog(std::move(dialog));
    if (*current != nullptr) ui.focus(*current);
}

}  // namespace csweb::ui
