// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/details_screen.hpp"

#include "net/tmdb_service.hpp"

#include "core/guard.hpp"
#include "settings/preferences.hpp"
#include "ui/theme/home_tokens.hpp"
#include "ui/theme/theme.hpp"
#include "ui/widgets/art.hpp"
#include "ui/widgets/glass.hpp"
#include "ui/widgets/glow.hpp"
#include "ui/widgets/icons.hpp"
#include "ui/widgets/morph_dropdown.hpp"
#include "ui/widgets/pill_button.hpp"
#include "ui/widgets/poster_card.hpp"

#include "wnk/image/image.hpp"
#include "wnk/render/renderer.hpp"
#include "wnk/ui/forms.hpp"

#include "wnk/log.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>
#include <set>

namespace csweb::ui {

using namespace wnk::ui;

namespace {
constexpr const char *kCat = "csweb";
constexpr float kHeroPillH = 40.0f;
constexpr float kActionBtnH = 72.0f;
constexpr float kCircleBtnSize = 72.0f;
constexpr float kHeroPaddingX = 96.0f;
constexpr float kHeroBottomPeekY = 820.0f;  // top of first peeking row at 1080p
constexpr float kScrollBlurDist = 660.0f;   // 820 -> 160 so sections close the gap 1:1 with shrinking title
constexpr float kSectionTargetY = 160.0f;   // right below the pinned header title
constexpr float kTopBarY = 28.0f;
constexpr float kSectionGap = 32.0f;
constexpr float kRailGap = 20.0f;

// Card dimensions
constexpr float kEpCardW = 420.0f;
constexpr float kEpThumbH = 236.0f;
constexpr float kEpCardH = 440.0f;
constexpr float kCastCardW = 190.0f;
constexpr float kCastCardH = 240.0f;
constexpr float kCastAvatarSz = 130.0f;
constexpr float kTrailerCardW = 360.0f;
constexpr float kTrailerCardH = 264.0f;

bool present(const std::string &s) { return !s.empty() && s != "null"; }

float smoothstep01(float edge0, float edge1, float x) {
    const float t = std::clamp((x - edge0) / std::max(0.0001f, edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

std::string format_date(long long ms) {
    if (ms <= 0) return {};
    time_t sec = static_cast<time_t>(ms > 100000000000LL ? ms / 1000LL : ms);
    std::tm tm{};
#ifdef _WIN32
    if (gmtime_s(&tm, &sec) != 0) return {};
#else
    if (gmtime_r(&sec, &tm) == nullptr) return {};
#endif
    char buf[32];
    if (std::strftime(buf, sizeof(buf), "%b %d, %Y", &tm) == 0) return {};
    return buf;
}

std::string initials_of(const std::string &name) {
    std::string out;
    bool next = true;
    for (unsigned char ch : name) {
        if (std::isspace(ch)) {
            next = true;
        } else if (next && std::isalpha(ch)) {
            out += static_cast<char>(std::toupper(ch));
            next = false;
            if (out.size() >= 2) break;
        }
    }
    return out.empty() ? "?" : out;
}

// Helper to cover-crop, overscan (cropping baked-in borders/corners), and round-rect-clip an RGBA image.
std::shared_ptr<std::vector<uint8_t>> cover_round_rgba(const wnk::image::ImageRGBA &src, int dst_w, int dst_h,
                                                       float radius_px, float overscan = 1.04f) {
    if (src.width <= 0 || src.height <= 0 || dst_w <= 0 || dst_h <= 0) return nullptr;
    auto out = std::make_shared<std::vector<uint8_t>>(static_cast<size_t>(dst_w) * dst_h * 4);
    const float sa = static_cast<float>(src.width) / static_cast<float>(src.height);
    const float da = static_cast<float>(dst_w) / static_cast<float>(dst_h);
    float crop_w = static_cast<float>(src.width);
    float crop_h = static_cast<float>(src.height);
    if (sa > da) crop_w = crop_h * da;
    else crop_h = crop_w / da;
    crop_w /= overscan;
    crop_h /= overscan;
    const float ox = (src.width - crop_w) * 0.5f;
    const float oy = (src.height - crop_h) * 0.5f;

    const float r = std::min(radius_px, std::min(dst_w, dst_h) * 0.5f);
    const float r2 = r * r;
    const float r_in = std::max(0.0f, r - 1.2f);
    const float r_in2 = r_in * r_in;

    for (int y = 0; y < dst_h; ++y) {
        const int sy = std::clamp(static_cast<int>(oy + ((y + 0.5f) / dst_h) * crop_h), 0, src.height - 1);
        const float dy = (y < r) ? (r - (y + 0.5f)) : (y >= dst_h - r ? ((y + 0.5f) - (dst_h - r)) : 0.0f);
        for (int x = 0; x < dst_w; ++x) {
            const int sx = std::clamp(static_cast<int>(ox + ((x + 0.5f) / dst_w) * crop_w), 0, src.width - 1);
            const size_t si = (static_cast<size_t>(sy) * src.width + sx) * 4;
            const size_t di = (static_cast<size_t>(y) * dst_w + x) * 4;
            uint8_t a = src.pixels[si + 3];
            if (dy > 0.0f) {
                const float dx = (x < r) ? (r - (x + 0.5f)) : (x >= dst_w - r ? ((x + 0.5f) - (dst_w - r)) : 0.0f);
                if (dx > 0.0f) {
                    const float d2 = dx * dx + dy * dy;
                    if (d2 >= r2) a = 0;
                    else if (d2 > r_in2) a = static_cast<uint8_t>(a * std::clamp(r - std::sqrt(d2), 0.0f, 1.0f));
                }
            }
            (*out)[di + 0] = src.pixels[si + 0];
            (*out)[di + 1] = src.pixels[si + 1];
            (*out)[di + 2] = src.pixels[si + 2];
            (*out)[di + 3] = a;
        }
    }
    return out;
}

std::shared_ptr<std::vector<uint8_t>> clip_circle_rgba(const wnk::image::ImageRGBA &src) {
    const int sz = std::min(src.width, src.height);
    return cover_round_rgba(src, sz, sz, sz * 0.5f, 1.0f);
}

}  // namespace

// ====================================================================================================
// DetailsBackdropLayer: decode-first A/B sharp + pre-blurred copy crossfaded by scroll p
// ====================================================================================================
class DetailsBackdropLayer : public View {
 public:
    DetailsBackdropLayer() { set_focusable(false); }

    ~DetailsBackdropLayer() override {
        if (ticket_ != 0 && glass::images()) glass::images()->cancel(ticket_);
        if (renderer_ != nullptr) {
            if (out_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(out_tex_);
            if (out_blur_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(out_blur_tex_);
            if (in_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(in_tex_);
            if (in_blur_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(in_blur_tex_);
        }
    }

    void set_url(const std::string &url) {
        if (url == url_ || url.empty()) return;
        url_ = url;
        const uint64_t tok = ++req_token_;
        if (ticket_ != 0 && glass::images()) {
            glass::images()->cancel(ticket_);
            ticket_ = 0;
        }
        if (!glass::images()) return;
        in_ready_ = false;
        in_dirty_ = false;
        in_rgba_.reset();
        in_blur_img_.reset();
        if (auto it = blur_cache_.find(url_); it != blur_cache_.end() && it->second) {
            in_blur_img_ = it->second;
        } else {
            blur_src_.set_url(url_);
        }
        WNK_LOGD(kCat, "details backdrop set_url tok=%llu url=%s", static_cast<unsigned long long>(tok), url_.c_str());
        ticket_ = glass::images()->request({url_, 1920, 1080}, life_.weak(), [this, url, tok](wnk::image::ImageResult r) {
            ticket_ = 0;
            if (tok != req_token_ || url != url_) return;
            if (r.error != wnk::image::ImageError::None || !r.image || r.image->width <= 0) {
                WNK_LOGW(kCat, "details backdrop load failed: %s (err=%d)", url.c_str(), static_cast<int>(r.error));
                return;
            }
            in_rgba_ = r.image;
            in_w_ = r.image->width;
            in_h_ = r.image->height;
            in_blur_img_ = blur_src_.image();
            in_dirty_ = true;
            in_ready_ = true;
            cf_t_ = (out_tex_ == wnk::render::kNoTexture) ? 1.0f : 0.0f;
            invalidate();
        });
    }

    void set_blur_progress(float p) { p_ = std::isfinite(p) ? std::clamp(p, 0.0f, 1.0f) : 0.0f; }

 protected:
    void update(Ui &, float dt) override {
        // Only accept blur_src_.image() when it actually produced a NEW Blurred instance for url_
        if (!url_.empty() && blur_url_ != url_ && !blur_dirty_) {
            if (auto it = blur_cache_.find(url_); it != blur_cache_.end() && it->second) {
                out_blur_img_ = it->second;
                blur_url_ = url_;
                blur_dirty_ = true;
                invalidate();
            } else if (auto b = blur_src_.image(); b && b->width > 0 && b.get() != last_blur_ptr_) {
                last_blur_ptr_ = b.get();
                blur_cache_[url_] = b;
                out_blur_img_ = b;
                blur_url_ = url_;
                blur_dirty_ = true;
                invalidate();
            }
        }
        if (in_ready_ && in_blur_tex_ == wnk::render::kNoTexture && !in_blur_dirty_) {
            if (auto it = blur_cache_.find(url_); it != blur_cache_.end() && it->second) {
                in_blur_img_ = it->second;
                in_blur_dirty_ = true;
                invalidate();
            } else if (auto b = blur_src_.image(); b && b->width > 0 && b.get() != last_blur_ptr_) {
                last_blur_ptr_ = b.get();
                blur_cache_[url_] = b;
                in_blur_img_ = b;
                in_blur_dirty_ = true;
                invalidate();
            }
        }
        if (!in_ready_ || in_dirty_ || in_tex_ == wnk::render::kNoTexture) return;
        if (cf_t_ < 1.0f) cf_t_ = std::min(1.0f, cf_t_ + dt / 0.55f);
        if (cf_t_ >= 1.0f) {
            if (renderer_ != nullptr) {
                if (out_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(out_tex_);
                if (out_blur_tex_ != wnk::render::kNoTexture && in_blur_tex_ != wnk::render::kNoTexture) {
                    renderer_->destroy_texture(out_blur_tex_);
                }
            }
            out_tex_ = in_tex_;
            out_w_ = in_w_;
            out_h_ = in_h_;
            if (in_blur_tex_ != wnk::render::kNoTexture) {
                out_blur_tex_ = in_blur_tex_;
                out_blur_img_ = in_blur_img_;
                blur_url_ = url_;
            }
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
        if (blur_dirty_ && out_blur_img_ && out_blur_img_->width > 0) {
            renderer_ = &r;
            if (out_blur_tex_ != wnk::render::kNoTexture) r.destroy_texture(out_blur_tex_);
            out_blur_tex_ = r.create_texture(out_blur_img_->width, out_blur_img_->height, out_blur_img_->rgba.data());
            blur_dirty_ = false;
        }
        if (in_blur_dirty_ && in_blur_img_ && in_blur_img_->width > 0) {
            renderer_ = &r;
            if (in_blur_tex_ != wnk::render::kNoTexture) r.destroy_texture(in_blur_tex_);
            in_blur_tex_ = r.create_texture(in_blur_img_->width, in_blur_img_->height, in_blur_img_->rgba.data());
            in_blur_dirty_ = false;
        }
        if (in_dirty_ && in_rgba_) {
            if (renderer_ != nullptr) {
                if (in_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(in_tex_);
                if (in_blur_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(in_blur_tex_);
            }
            renderer_ = &r;
            in_tex_ = r.create_texture(in_w_, in_h_, in_rgba_->pixels.data());
            in_rgba_.reset();
            if (!in_blur_img_) in_blur_img_ = blur_src_.image();
            if (in_blur_img_ && in_blur_img_->width > 0) {
                in_blur_tex_ = r.create_texture(in_blur_img_->width, in_blur_img_->height, in_blur_img_->rgba.data());
            } else {
                in_blur_tex_ = wnk::render::kNoTexture;
            }
            in_dirty_ = false;
            if (out_tex_ == wnk::render::kNoTexture || cf_t_ >= 1.0f) {
                if (out_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(out_tex_);
                if (out_blur_tex_ != wnk::render::kNoTexture && in_blur_tex_ != wnk::render::kNoTexture) {
                    renderer_->destroy_texture(out_blur_tex_);
                }
                out_tex_ = in_tex_;
                out_w_ = in_w_;
                out_h_ = in_h_;
                if (in_blur_tex_ != wnk::render::kNoTexture) {
                    out_blur_tex_ = in_blur_tex_;
                    out_blur_img_ = in_blur_img_;
                    blur_url_ = url_;
                }
                in_tex_ = wnk::render::kNoTexture;
                in_blur_tex_ = wnk::render::kNoTexture;
                in_blur_img_.reset();
                in_ready_ = false;
                cf_t_ = 1.0f;
            }
        }

        // Fallback dark gradient/background
        r.fill_rect(f, ui.fade(theme::kBackground));

        const float cf = (in_ready_ && in_tex_ != wnk::render::kNoTexture) ? smoothstep01(0.0f, 1.0f, cf_t_) : 0.0f;
        const float sharp_alpha = ui.alpha() * (1.0f - p_);
        if (sharp_alpha > 0.004f) {
            if (out_tex_ != wnk::render::kNoTexture) draw_cover(r, out_tex_, out_w_, out_h_, f, sharp_alpha);
            if (in_ready_ && in_tex_ != wnk::render::kNoTexture) {
                draw_cover(r, in_tex_, in_w_, in_h_, f, sharp_alpha * cf);
            }
        }

        // Pre-blurred layer cross-faded by p_ (on-demand guard: never show stale blur from another URL)
        if (p_ > 0.004f) {
            const float blur_a = ui.alpha() * p_;
            const bool blur_matches = (!url_.empty() && blur_url_ == url_);
            if (blur_matches && out_blur_tex_ != wnk::render::kNoTexture && out_blur_img_) {
                draw_cover(r, out_blur_tex_, out_blur_img_->width, out_blur_img_->height, f, blur_a);
                if (in_ready_ && in_blur_tex_ != wnk::render::kNoTexture && in_blur_img_) {
                    draw_cover(r, in_blur_tex_, in_blur_img_->width, in_blur_img_->height, f, blur_a * cf);
                }
            } else if (out_tex_ != wnk::render::kNoTexture) {
                // Fallback while new blur builds: keep current sharp image darkened (never old image's blur)
                draw_cover(r, out_tex_, out_w_, out_h_, f, blur_a);
                r.fill_rect(f, theme::kBackground.with_alpha(0.68f * blur_a));
            }
        }

        // Legibility scrims (left + bottom for hero, plus shared blur scrims when scrolled)
        const float left_a = 0.85f * (1.0f - p_) + home_tokens::kSharedBlurLeftScrimAlpha * p_;
        const float bot_a = 0.88f * (1.0f - p_) + home_tokens::kSharedBlurBottomScrimAlpha * p_;
        draw_ramp(ui, {f.x, f.y, f.w * 0.65f, f.h}, theme::kBackground, left_a, 0.0f, true);
        draw_ramp(ui, {f.x, f.y + f.h * 0.45f, f.w, f.h * 0.55f}, theme::kBackground, 0.0f, bot_a, false);
        if (p_ > 0.01f) {
            r.fill_rect(f, theme::kBackground.with_alpha(home_tokens::kSharedBlurBaseScrimAlpha * p_ * ui.alpha()));
        }

        auto pub_img = (in_ready_ && cf >= 0.5f && in_blur_img_) ? in_blur_img_ : out_blur_img_;
        if (pub_img) {
            glass::publish(ui, {pub_img, f, left_a, 0.65f, 0.55f, true});
        }
    }

 private:
    std::string url_;
    std::string blur_url_;
    uint64_t req_token_ = 0;
    const glass::Blurred *last_blur_ptr_ = nullptr;
    std::map<std::string, std::shared_ptr<const glass::Blurred>> blur_cache_;
    wnk::image::ImageTicket ticket_ = 0;
    glass::BlurSource blur_src_;
    wnk::render::Renderer *renderer_ = nullptr;

    wnk::render::TextureId out_tex_ = wnk::render::kNoTexture;
    int out_w_ = 0, out_h_ = 0;
    wnk::render::TextureId out_blur_tex_ = wnk::render::kNoTexture;
    std::shared_ptr<const glass::Blurred> out_blur_img_;

    wnk::render::TextureId in_tex_ = wnk::render::kNoTexture;
    int in_w_ = 0, in_h_ = 0;
    std::shared_ptr<const wnk::image::ImageRGBA> in_rgba_;
    wnk::render::TextureId in_blur_tex_ = wnk::render::kNoTexture;
    std::shared_ptr<const glass::Blurred> in_blur_img_;
    bool in_dirty_ = false, in_ready_ = false;
    bool blur_dirty_ = false, in_blur_dirty_ = false;
    float cf_t_ = 1.0f;
    float p_ = 0.0f;
    wnk::async::Lifetime life_;
};

// ====================================================================================================
// DetailsEpisodeCard: 16:9 rounded thumbnail + "▶ Xm" + frosted text card on focus
// ====================================================================================================
class DetailsEpisodeCard : public View {
 public:
    DetailsEpisodeCard(const runtime::Episode &ep, std::string fallback_img, float progress, ClickHandler on_click)
        : ep_(ep),
          img_url_(!ep.poster_url.empty() ? ep.poster_url : std::move(fallback_img)),
          progress_(progress),
          on_click_(std::move(on_click)) {
        set_focusable(true);
        set_focus_ring(false);
        const std::string ep_tag = "EPISODE " + std::to_string(ep_.episode);
        ep_lbl_ = &add<Label>(ep_tag, TextRole::Small);
        ep_lbl_->set_font_size(18.0f).set_bold(true).set_color(wnk::render::Color::hex(0xFFFFFFB3));

        const std::string title = present(ep_.name) ? ep_.name : ep_tag;
        title_lbl_ = &add<Label>(title, TextRole::Body);
        title_lbl_->set_font_size(24.0f).set_bold(true).set_color(home_tokens::kWhite).set_max_lines(2);

        desc_lbl_ = &add<Label>(present(ep_.description) ? ep_.description : std::string(), TextRole::Small);
        desc_lbl_->set_font_size(20.0f).set_color(wnk::render::Color::hex(0xFFFFFFB8)).set_max_lines(4);

        date_lbl_ = &add<Label>(format_date(ep_.date), TextRole::Small);
        date_lbl_->set_font_size(18.0f).set_color(wnk::render::Color::hex(0xFFFFFF8C)).set_max_lines(1);
    }

    ~DetailsEpisodeCard() override {
        if (ticket_ != 0 && glass::images()) glass::images()->cancel(ticket_);
        if (renderer_ != nullptr && tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(tex_);
    }

    bool clips_children() const override { return false; }
    std::string accessible_text() const override { return title_lbl_->text(); }

 protected:
    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (e.phase == wnk::input::Phase::Release) return false;
        if (e.action == wnk::input::Action::Confirm && on_click_) {
            on_click_(ui);
            return true;
        }
        return false;
    }

    void layout_content(Ui &ui, const wnk::Rect &c) override {
        thumb_rect_ = {c.x, c.y, c.w, kEpThumbH};
        if (tex_ == wnk::render::kNoTexture && ticket_ == 0 && !img_url_.empty() && glass::images()) {
            const int rw = std::max(1, static_cast<int>(c.w));
            const int rh = std::max(1, static_cast<int>(kEpThumbH));
            const std::string u = img_url_;
            ticket_ = glass::images()->request({u, rw, rh}, life_.weak(), [this, rw, rh](wnk::image::ImageResult r) {
                ticket_ = 0;
                if (r.error != wnk::image::ImageError::None || !r.image) return;
                rounded_rgba_ = cover_round_rgba(*r.image, rw, rh, theme::kTileRadius, 1.04f);
                tex_w_ = rw;
                tex_h_ = rh;
                tex_dirty_ = true;
                invalidate();
            });
        }
        const float text_y = c.y + kEpThumbH + 12.0f;
        const float pad = 14.0f;
        panel_rect_ = {c.x, c.y + kEpThumbH + 4.0f, c.w, c.bottom() - (c.y + kEpThumbH + 4.0f)};
        float y = text_y + 4.0f;
        const float tw = c.w - pad * 2.0f;
        ep_lbl_->layout(ui, {c.x + pad, y, tw, 24.0f});
        y += 26.0f;
        const wnk::Size tsz = title_lbl_->measure(ui, {tw, 60.0f});
        title_lbl_->layout(ui, {c.x + pad, y, tw, tsz.h});
        y += tsz.h + 6.0f;
        if (!desc_lbl_->text().empty()) {
            const float avail = std::max(0.0f, c.bottom() - y - (date_lbl_->text().empty() ? 10.0f : 34.0f));
            const wnk::Size dsz = desc_lbl_->measure(ui, {tw, avail});
            desc_lbl_->layout(ui, {c.x + pad, y, tw, std::min(avail, dsz.h)});
            y += std::min(avail, dsz.h) + 6.0f;
        }
        if (!date_lbl_->text().empty()) {
            date_lbl_->layout(ui, {c.x + pad, c.bottom() - 30.0f, tw, 22.0f});
        }
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        const bool foc = ui.is_focused(this);
        focus_t_.target = foc ? 1.0f : 0.0f;
        focus_t_.step(dt);
        set_translation({0.0f, -6.0f * focus_t_.value});
    }

    void draw(Ui &ui) override {
        auto &r = ui.renderer();
        if (tex_dirty_ && rounded_rgba_) {
            if (renderer_ != nullptr && tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(tex_);
            renderer_ = &r;
            tex_ = r.create_texture(tex_w_, tex_h_, rounded_rgba_->data());
            rounded_rgba_.reset();
            tex_dirty_ = false;
        }
        // Thumbnail
        r.fill_rect(thumb_rect_, wnk::render::Color::hex(0x1C1F26FF).with_alpha(ui.alpha()), theme::kTileRadius);
        if (tex_ != wnk::render::kNoTexture) {
            r.draw_image(tex_, thumb_rect_, home_tokens::kWhite.with_alpha(ui.alpha()));
        }
        // Duration badge bottom-left of thumbnail
        if (ep_.run_time > 0) {
            const std::string dur = "\xE2\x96\xB6 " + std::to_string(ep_.run_time) + "m";
            wnk::render::TextStyle ts{ui.theme().bold, 18.0f, home_tokens::kWhite.with_alpha(ui.alpha())};
            const float tw = r.measure_text(ts, dur);
            const float bw = tw + 20.0f;
            const wnk::Rect pill{thumb_rect_.x + 12.0f, thumb_rect_.bottom() - 38.0f, bw, 28.0f};
            r.fill_rect(pill, wnk::render::Color::hex(0x00000099).with_alpha(ui.alpha()), 14.0f);
            r.draw_text(ts, {pill.x + 10.0f, pill.y + 20.0f}, dur);
        }
        // Progress bar
        if (progress_ > 0.01f) {
            const wnk::Rect bar_bg{thumb_rect_.x + 12.0f, thumb_rect_.bottom() - 8.0f, thumb_rect_.w - 24.0f, 4.0f};
            r.fill_rect(bar_bg, wnk::render::Color::hex(0xFFFFFF40).with_alpha(ui.alpha()), 2.0f);
            r.fill_rect({bar_bg.x, bar_bg.y, bar_bg.w * std::clamp(progress_, 0.0f, 1.0f), bar_bg.h},
                        home_tokens::kWhite.with_alpha(ui.alpha()), 2.0f);
        }
        // Frosted text panel behind episode text when focused/hovered
        if (focus_t_.value > 0.01f) {
            const float a = ui.alpha() * focus_t_.value;
            r.fill_rect(panel_rect_, wnk::render::Color::hex(0xEBEDF0FF).with_alpha(0.16f * a), theme::kTileRadius);
            r.stroke_rect(panel_rect_, home_tokens::kWhite.with_alpha(0.45f * a), 1.5f, theme::kTileRadius);
        }
    }

 private:
    runtime::Episode ep_;
    std::string img_url_;
    float progress_ = 0.0f;
    ClickHandler on_click_;
    Label *ep_lbl_ = nullptr;
    Label *title_lbl_ = nullptr;
    Label *desc_lbl_ = nullptr;
    Label *date_lbl_ = nullptr;
    wnk::Rect thumb_rect_{};
    wnk::Rect panel_rect_{};
    wnk::ui::Smoothed focus_t_{0.0f, 0.0f, 16.0f, 0.0f};

    wnk::image::ImageTicket ticket_ = 0;
    std::shared_ptr<std::vector<uint8_t>> rounded_rgba_;
    int tex_w_ = 0, tex_h_ = 0;
    bool tex_dirty_ = false;
    wnk::render::Renderer *renderer_ = nullptr;
    wnk::render::TextureId tex_ = wnk::render::kNoTexture;
    wnk::async::Lifetime life_;
};

// ====================================================================================================
// DetailsCastCard: 130px circular avatar (photo or initials on grey circle) + name + role
// ====================================================================================================
class DetailsCastCard : public View {
 public:
    explicit DetailsCastCard(const runtime::Actor &actor) : actor_(actor) {
        set_focusable(true);
        set_focus_ring(false);
        name_lbl_ = &add<Label>(actor_.name, TextRole::Body);
        name_lbl_->set_font_size(22.0f).set_bold(true).set_color(home_tokens::kWhite).set_max_lines(2)
            .set_align(Align::Center, Align::Start);
        role_lbl_ = &add<Label>(present(actor_.role) ? actor_.role : std::string(), TextRole::Small);
        role_lbl_->set_font_size(19.0f).set_color(wnk::render::Color::hex(0xFFFFFF99)).set_max_lines(2)
            .set_align(Align::Center, Align::Start);
    }

    ~DetailsCastCard() override {
        if (ticket_ != 0 && glass::images()) glass::images()->cancel(ticket_);
        if (renderer_ != nullptr && tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(tex_);
    }

    bool clips_children() const override { return false; }
    std::string accessible_text() const override { return actor_.name; }

 protected:
    void layout_content(Ui &ui, const wnk::Rect &c) override {
        avatar_rect_ = {c.cx() - kCastAvatarSz * 0.5f, c.y + 8.0f, kCastAvatarSz, kCastAvatarSz};
        if (tex_ == wnk::render::kNoTexture && ticket_ == 0 && !tried_ && present(actor_.image) && glass::images()) {
            tried_ = true;
            std::string img_url = actor_.image;
            if (img_url.rfind("//", 0) == 0) img_url = "https:" + img_url;
            const int sz = static_cast<int>(kCastAvatarSz);
            ticket_ = glass::images()->request({img_url, sz, sz}, life_.weak(),
                                                [this, img_url](wnk::image::ImageResult r) {
                                                    ticket_ = 0;
                                                    if (r.error != wnk::image::ImageError::None || !r.image) {
                                                        WNK_LOGW(kCat, "cast img fail name='%s' url='%s' err=%d",
                                                                 actor_.name.c_str(), img_url.c_str(),
                                                                 static_cast<int>(r.error));
                                                        return;
                                                    }
                                                    circ_rgba_ = clip_circle_rgba(*r.image);
                                                    tex_w_ = std::min(r.image->width, r.image->height);
                                                    tex_h_ = tex_w_;
                                                    tex_dirty_ = true;
                                                    invalidate();
                                                });
        }
        const float ny = avatar_rect_.bottom() + 12.0f;
        const wnk::Size nsz = name_lbl_->measure(ui, {c.w, 54.0f});
        name_lbl_->layout(ui, {c.x, ny, c.w, nsz.h});
        if (!role_lbl_->text().empty()) {
            role_lbl_->layout(ui, {c.x, ny + nsz.h + 2.0f, c.w, 44.0f});
        }
    }

    void update(Ui &ui, float dt) override {
        focus_t_.target = ui.is_focused(this) ? 1.0f : 0.0f;
        focus_t_.step(dt);
        set_translation({0.0f, -5.0f * focus_t_.value});
    }

    void draw(Ui &ui) override {
        auto &r = ui.renderer();
        if (tex_dirty_ && circ_rgba_) {
            if (renderer_ != nullptr && tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(tex_);
            renderer_ = &r;
            tex_ = r.create_texture(tex_w_, tex_h_, circ_rgba_->data());
            circ_rgba_.reset();
            tex_dirty_ = false;
        }
        const float rad = kCastAvatarSz * 0.5f;
        r.fill_rect(avatar_rect_, wnk::render::Color::hex(0x3A3D45FF).with_alpha(ui.alpha()), rad);
        if (tex_ != wnk::render::kNoTexture) {
            r.draw_image(tex_, avatar_rect_, home_tokens::kWhite.with_alpha(ui.alpha()));
        } else {
            const std::string ini = initials_of(actor_.name);
            wnk::render::TextStyle ts{ui.theme().bold, 42.0f, home_tokens::kWhite.with_alpha(ui.alpha())};
            const float iw = r.measure_text(ts, ini);
            r.draw_text(ts, {avatar_rect_.cx() - iw * 0.5f, avatar_rect_.cy() + 14.0f}, ini);
        }
    }

 private:
    runtime::Actor actor_;
    Label *name_lbl_ = nullptr;
    Label *role_lbl_ = nullptr;
    wnk::Rect avatar_rect_{};
    wnk::ui::Smoothed focus_t_{0.0f, 0.0f, 16.0f, 0.0f};
    bool tried_ = false;
    wnk::image::ImageTicket ticket_ = 0;
    std::shared_ptr<std::vector<uint8_t>> circ_rgba_;
    int tex_w_ = 0, tex_h_ = 0;
    bool tex_dirty_ = false;
    wnk::render::Renderer *renderer_ = nullptr;
    wnk::render::TextureId tex_ = wnk::render::kNoTexture;
    wnk::async::Lifetime life_;
};

// ====================================================================================================
// DetailsTrailerCard: 16:9 tile + title below
// ====================================================================================================
class DetailsTrailerCard : public View {
 public:
    DetailsTrailerCard(std::string title, std::string thumb_url, ClickHandler on_click)
        : thumb_url_(std::move(thumb_url)), on_click_(std::move(on_click)) {
        set_focusable(true);
        set_focus_ring(false);
        lbl_ = &add<Label>(std::move(title), TextRole::Body);
        lbl_->set_font_size(22.0f).set_bold(true).set_color(home_tokens::kWhite).set_max_lines(2);
    }

    ~DetailsTrailerCard() override {
        if (ticket_ != 0 && glass::images()) glass::images()->cancel(ticket_);
        if (renderer_ != nullptr && tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(tex_);
    }

    bool clips_children() const override { return false; }

 protected:
    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (e.phase == wnk::input::Phase::Release) return false;
        if (e.action == wnk::input::Action::Confirm && on_click_) {
            on_click_(ui);
            return true;
        }
        return false;
    }

    void layout_content(Ui &ui, const wnk::Rect &c) override {
        thumb_rect_ = {c.x, c.y, c.w, 202.0f};
        if (tex_ == wnk::render::kNoTexture && ticket_ == 0 && !tried_ && !thumb_url_.empty() && glass::images()) {
            tried_ = true;
            ticket_ = glass::images()->request({thumb_url_, 360, 202}, life_.weak(), [this](wnk::image::ImageResult r) {
                ticket_ = 0;
                if (r.error != wnk::image::ImageError::None || !r.image) return;
                rgba_ = cover_round_rgba(*r.image, 360, 202, theme::kTileRadius, 1.04f);
                tex_w_ = 360;
                tex_h_ = 202;
                tex_dirty_ = true;
                invalidate();
            });
        }
        lbl_->layout(ui, {c.x + 4.0f, thumb_rect_.bottom() + 10.0f, c.w - 8.0f, 48.0f});
    }

    void update(Ui &ui, float dt) override {
        focus_t_.target = ui.is_focused(this) ? 1.0f : 0.0f;
        focus_t_.step(dt);
        set_translation({0.0f, -5.0f * focus_t_.value});
    }

    void draw(Ui &ui) override {
        auto &r = ui.renderer();
        if (tex_dirty_ && rgba_) {
            if (renderer_ != nullptr && tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(tex_);
            renderer_ = &r;
            tex_ = r.create_texture(tex_w_, tex_h_, rgba_->data());
            rgba_.reset();
            tex_dirty_ = false;
        }
        r.fill_rect(thumb_rect_, wnk::render::Color::hex(0x1C1F26FF).with_alpha(ui.alpha()), theme::kTileRadius);
        if (tex_ != wnk::render::kNoTexture) {
            r.draw_image(tex_, thumb_rect_, home_tokens::kWhite.with_alpha(ui.alpha()));
        }
        // Subtle play circle at center
        const wnk::Rect play_c{thumb_rect_.cx() - 28.0f, thumb_rect_.cy() - 28.0f, 56.0f, 56.0f};
        r.fill_rect(play_c, wnk::render::Color::hex(0x00000088).with_alpha(ui.alpha()), 28.0f);
        wnk::render::TextStyle ts{ui.theme().bold, 24.0f, home_tokens::kWhite.with_alpha(ui.alpha())};
        const std::string tri = "\xE2\x96\xB6";
        const float tw = r.measure_text(ts, tri);
        r.draw_text(ts, {play_c.cx() - tw * 0.5f + 2.0f, play_c.cy() + 8.0f}, tri);
        if (focus_t_.value > 0.01f) {
            r.stroke_rect(thumb_rect_, home_tokens::kWhite.with_alpha(ui.alpha() * focus_t_.value), 2.5f,
                          theme::kTileRadius);
        }
    }

 private:
    std::string thumb_url_;
    ClickHandler on_click_;
    Label *lbl_ = nullptr;
    wnk::Rect thumb_rect_{};
    wnk::ui::Smoothed focus_t_{0.0f, 0.0f, 16.0f, 0.0f};
    bool tried_ = false;
    wnk::image::ImageTicket ticket_ = 0;
    std::shared_ptr<std::vector<uint8_t>> rgba_;
    int tex_w_ = 0, tex_h_ = 0;
    bool tex_dirty_ = false;
    wnk::render::Renderer *renderer_ = nullptr;
    wnk::render::TextureId tex_ = wnk::render::kNoTexture;
    wnk::async::Lifetime life_;
};

// ====================================================================================================
// DetailsOptionDropdown: reusable MorphDropdown for Sub/Dub and Episode Range
// ====================================================================================================
class DetailsOptionDropdown : public MorphDropdown {
 public:
    DetailsOptionDropdown(View &anchor, std::function<void(Ui &, size_t)> on_select)
        : MorphDropdown(anchor, home_tokens::kTileRadius), on_select_(std::move(on_select)) {
        list_ = &body().add<ScrollList>(kRowHeight, 12.0f, 10.0f);
        chev_up_ = &body().add<IconView>(icon_url("chevron-up"));
        chev_up_->set_visible(false);
        chev_down_ = &body().add<IconView>(icon_url("chevron-down"));
        chev_down_->set_visible(false);
    }

    void open(Ui &ui, const std::vector<std::string> &options, size_t selected_idx) {
        list_->clear_children();
        list_->set_items_count(options.size());
        count_ = options.size();
        View *sel_row = nullptr;
        for (size_t i = 0; i < options.size(); ++i) {
            auto &r = list_->add<OptionRow>(options[i], "", i == selected_idx, [this, i](Ui &u) {
                if (on_select_) on_select_(u, i);
                close_morph(u);
            });
            if (i == selected_idx) {
                sel_row = &r;
                list_->request_initial_scroll(i);
            }
        }
        open_morph(ui);
        if (sel_row) ui.focus(sel_row);
    }

 protected:
    wnk::Rect compute_target_rect() const override {
        const wnk::Rect a = anchor().screen_rect();
        const float w = std::max(300.0f, a.w + 80.0f);
        const float h = std::min(420.0f, static_cast<float>(std::max<size_t>(1, count_)) * kRowHeight + 24.0f);
        const float x = std::min(1920.0f - 60.0f - w, std::max(60.0f, a.x));
        float y = a.bottom() + 10.0f;
        if (y + h > 1040.0f) y = std::max(40.0f, a.y - 10.0f - h);
        return {x, y, w, h};
    }

    void layout_body(Ui &ui, const wnk::Rect &tgt) override {
        list_->layout(ui, tgt);
        const float csz = 20.0f;
        chev_up_->layout(ui, {tgt.cx() - csz * 0.5f, tgt.y + 4.0f, csz, csz});
        chev_down_->layout(ui, {tgt.cx() - csz * 0.5f, tgt.bottom() - 4.0f - csz, csz, csz});
    }

    void update_body(Ui &, float, float content_a) override {
        chev_up_->set_visible(content_a > 0.05f && list_->can_scroll_up());
        chev_down_->set_visible(content_a > 0.05f && list_->can_scroll_down());
    }

    bool on_wheel(Ui &ui, float notches) override {
        if (!is_open()) return false;
        return list_->handle_wheel(ui, notches);
    }

 private:
    std::function<void(Ui &, size_t)> on_select_;
    ScrollList *list_ = nullptr;
    IconView *chev_up_ = nullptr;
    IconView *chev_down_ = nullptr;
    size_t count_ = 0;
};

// ====================================================================================================
// DetailsLibraryDropdown: MorphDropdown opened from "+" / check button on hero (Amendment C)
// ====================================================================================================
class DetailsLibraryDropdown : public MorphDropdown {
 public:
    DetailsLibraryDropdown(View &anchor, std::function<void(Ui &, library::WatchType)> on_select)
        : MorphDropdown(anchor, home_tokens::kTileRadius), on_select_(std::move(on_select)) {
        title_lbl_ = &body().add<Label>("Library", TextRole::Body);
        title_lbl_->set_font_size(24.0f).set_bold(true).set_color(home_tokens::kWhite).set_max_lines(1);
        sub_lbl_ = &body().add<Label>("Choose a list", TextRole::Small);
        sub_lbl_->set_font_size(19.0f).set_color(wnk::render::Color::hex(0xFFFFFF99)).set_max_lines(1);
        list_ = &body().add<ScrollList>(kRowHeight, 12.0f, 8.0f);
    }

    void open(Ui &ui, const std::string &show_title, library::WatchType current) {
        title_lbl_->set_text(present(show_title) ? show_title : "Library");
        list_->clear_children();
        const std::vector<library::WatchType> types = library::watch_types();
        size_t total = types.size() + (current != library::WatchType::None ? 1 : 0);
        list_->set_items_count(total);
        row_count_ = total;
        View *focus_row = nullptr;
        for (size_t i = 0; i < types.size(); ++i) {
            const library::WatchType wt = types[i];
            auto &r = list_->add<OptionRow>(library::watch_type_label(wt), "", wt == current,
                                            [this, wt](Ui &u) {
                                                if (on_select_) on_select_(u, wt);
                                                close_morph(u);
                                            });
            r.name = "details.lib." + std::to_string(static_cast<int>(wt));
            if (wt == current || (!focus_row && i == 0)) {
                focus_row = &r;
                if (wt == current) list_->request_initial_scroll(i);
            }
        }
        if (current != library::WatchType::None) {
            auto &rem = list_->add<OptionRow>("Remove from library", "trash", false, [this](Ui &u) {
                if (on_select_) on_select_(u, library::WatchType::None);
                close_morph(u);
            });
            rem.name = "details.lib.remove";
        }
        open_morph(ui);
        if (focus_row) ui.focus(focus_row);
    }

 protected:
    wnk::Rect compute_target_rect() const override {
        const wnk::Rect a = anchor().screen_rect();
        const float w = 380.0f;
        const float h = std::min(500.0f, 82.0f + static_cast<float>(std::max<size_t>(1, row_count_)) * kRowHeight + 20.0f);
        const float x = std::min(1920.0f - 60.0f - w, std::max(60.0f, a.x));
        float y = a.bottom() + 10.0f;
        if (y + h > 1040.0f) y = std::max(40.0f, a.y - 10.0f - h);
        return {x, y, w, h};
    }

    void layout_body(Ui &ui, const wnk::Rect &tgt) override {
        title_lbl_->layout(ui, {tgt.x + 22.0f, tgt.y + 14.0f, tgt.w - 44.0f, 30.0f});
        sub_lbl_->layout(ui, {tgt.x + 22.0f, tgt.y + 46.0f, tgt.w - 44.0f, 24.0f});
        list_->layout(ui, {tgt.x, tgt.y + 74.0f, tgt.w, std::max(0.0f, tgt.h - 78.0f)});
    }

    void update_body(Ui &, float, float) override {}

    bool on_wheel(Ui &ui, float notches) override {
        if (!is_open()) return false;
        return list_->handle_wheel(ui, notches);
    }

 private:
    std::function<void(Ui &, library::WatchType)> on_select_;
    Label *title_lbl_ = nullptr;
    Label *sub_lbl_ = nullptr;
    ScrollList *list_ = nullptr;
    size_t row_count_ = 0;
};

// ====================================================================================================
// DetailsTitleView: single continuous scroll-linked title (logo or text), p=0 hero -> p=1 header
// ====================================================================================================
class DetailsTitleView : public View {
 public:
    DetailsTitleView() { set_focusable(false); }

    ~DetailsTitleView() override {
        if (ticket_ != 0 && glass::images()) glass::images()->cancel(ticket_);
        if (renderer_ != nullptr && logo_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(logo_tex_);
    }

    void set_title(std::string text, std::string logo_url) {
        text_ = std::move(text);
        if (logo_url != logo_url_) {
            logo_url_ = std::move(logo_url);
            if (ticket_ != 0 && glass::images()) {
                glass::images()->cancel(ticket_);
                ticket_ = 0;
            }
            logo_ready_ = false;
            logo_fade_ = 0.0f;
            if (present(logo_url_) && glass::images()) {
                ticket_ = glass::images()->request({logo_url_, 640, 200}, life_.weak(),
                                                    [this, url = logo_url_](wnk::image::ImageResult r) {
                                                        ticket_ = 0;
                                                        if (url != logo_url_) return;
                                                        if (r.error != wnk::image::ImageError::None || !r.image ||
                                                            r.image->width <= 0) {
                                                            return;
                                                        }
                                                        logo_rgba_ = r.image;
                                                        logo_dirty_ = true;
                                                        logo_ready_ = true;
                                                        invalidate();
                                                    });
            }
        }
        invalidate();
    }

    void set_hero_origin(float x, float y, float max_w) {
        hero_x_ = x;
        hero_y_ = y;
        hero_max_w_ = max_w;
    }

    void set_scroll_state(float scroll_y, float sections_top) {
        scroll_y_ = scroll_y;
        sections_top_ = sections_top;
    }

 protected:
    void update(Ui &, float dt) override {
        if (logo_ready_ && logo_tex_ != wnk::render::kNoTexture && logo_fade_ < 1.0f) {
            logo_fade_ = std::min(1.0f, logo_fade_ + dt / 0.35f);
        }
    }

    void draw(Ui &ui) override {
        auto &r = ui.renderer();
        if (logo_dirty_ && logo_rgba_) {
            if (renderer_ != nullptr && logo_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(logo_tex_);
            renderer_ = &r;
            logo_w_ = logo_rgba_->width;
            logo_h_ = logo_rgba_->height;
            logo_tex_ = r.create_texture(logo_w_, logo_h_, logo_rgba_->pixels.data());
            logo_rgba_.reset();
            logo_dirty_ = false;
        }

        // Continuous 2-stage gap-driven animation:
        // Stage 1 (scroll 0 -> 440): hero -> gap-centered big title
        // Stage 2 (scroll 440 -> 720, as gap shrinks): gap-centered -> docked header title
        const float p1 = smoothstep01(0.0f, 1.0f, std::clamp(scroll_y_ / 440.0f, 0.0f, 1.0f));
        const float p2 = smoothstep01(0.0f, 1.0f, std::clamp((scroll_y_ - 440.0f) / 280.0f, 0.0f, 1.0f));
        const float hdr_cx = 960.0f;
        const float hdr_bot = 82.0f;
        const float gap = std::max(56.0f, sections_top_ - hdr_bot);
        const float gap_cy = hdr_bot + gap * 0.5f;
        const float dock_cy = kTopBarY + 26.0f;

        const float logo_a = (logo_tex_ != wnk::render::kNoTexture) ? logo_fade_ : 0.0f;
        const float text_a = 1.0f - logo_a;

        if (logo_a > 0.004f && logo_w_ > 0 && logo_h_ > 0) {
            const float aspect = static_cast<float>(logo_w_) / static_cast<float>(logo_h_);
            const float h0 = 110.0f;
            const float w0 = std::min(440.0f, h0 * aspect);
            const float h_gap = std::min(96.0f, gap * 0.55f);
            const float w_gap = std::min(400.0f, h_gap * aspect);
            const float h_dock = 44.0f;
            const float w_dock = std::min(220.0f, h_dock * aspect);

            const float w_mid = w0 + (w_gap - w0) * p1;
            const float h_mid = h0 + (h_gap - h0) * p1;
            const float w = w_mid + (w_dock - w_mid) * p2;
            const float h = h_mid + (h_dock - h_mid) * p2;

            const float x0 = hero_x_;
            const float y0 = hero_y_ - h0;
            const float x_mid = x0 + ((hdr_cx - w_mid * 0.5f) - x0) * p1;
            const float y_mid = y0 + ((gap_cy - h_mid * 0.5f) - y0) * p1;
            const float x = x_mid + ((hdr_cx - w * 0.5f) - x_mid) * p2;
            const float y = y_mid + ((dock_cy - h * 0.5f) - y_mid) * p2;
            r.draw_image(logo_tex_, {x, y, w, h}, home_tokens::kWhite.with_alpha(ui.alpha() * logo_a));
        }

        if (text_a > 0.004f && !text_.empty()) {
            const float sz_gap = std::clamp(gap * 0.24f, 34.0f, 56.0f);
            const float sz_mid = 72.0f + (sz_gap - 72.0f) * p1;
            const float sz = sz_mid + (30.0f - sz_mid) * p2;
            wnk::render::TextStyle ts{ui.theme().bold, sz, home_tokens::kWhite.with_alpha(ui.alpha() * text_a)};
            std::string shown = text_;
            const float max_w = hero_max_w_ + (820.0f - hero_max_w_) * p1;
            float tw = r.measure_text(ts, shown);
            while (tw > max_w && shown.size() > 4) {
                shown.pop_back();
                tw = r.measure_text(ts, shown + "…");
            }
            if (shown.size() < text_.size()) shown += "…";
            tw = r.measure_text(ts, shown);
            const float x0 = hero_x_;
            const float y0 = hero_y_ - 18.0f;
            const float x_mid = x0 + ((hdr_cx - tw * 0.5f) - x0) * p1;
            const float y_mid = y0 + ((gap_cy + sz * 0.32f) - y0) * p1;
            const float x = x_mid + ((hdr_cx - tw * 0.5f) - x_mid) * p2;
            const float y = y_mid + ((dock_cy + sz * 0.34f) - y_mid) * p2;
            r.draw_text(ts, {x, y}, shown);
        }
    }

 private:
    std::string text_, logo_url_;
    float hero_x_ = kHeroPaddingX, hero_y_ = 460.0f, hero_max_w_ = 960.0f;
    float scroll_y_ = 0.0f, sections_top_ = kHeroBottomPeekY;
    wnk::image::ImageTicket ticket_ = 0;
    std::shared_ptr<const wnk::image::ImageRGBA> logo_rgba_;
    wnk::render::Renderer *renderer_ = nullptr;
    wnk::render::TextureId logo_tex_ = wnk::render::kNoTexture;
    int logo_w_ = 0, logo_h_ = 0;
    bool logo_dirty_ = false, logo_ready_ = false;
    float logo_fade_ = 0.0f;
    wnk::async::Lifetime life_;
};

// ====================================================================================================
// DetailsAboutSection: Frosted About card (left) + Information columns (right), top-aligned
// ====================================================================================================
class DetailsAboutSection : public View {
 public:
    DetailsAboutSection() {
        set_focusable(true);  // allows D-pad Down / Info button to scroll cleanly to About
        card_ = &add<Column>(12.0f);
        card_title_ = &card_->add<Label>("", TextRole::Body);
        card_title_->set_font_size(28.0f).set_bold(true).set_color(home_tokens::kWhite).set_max_lines(2);
        card_genres_ = &card_->add<Label>("", TextRole::Small);
        card_genres_->set_font_size(20.0f).set_color(wnk::render::Color::hex(0xFFFFFF99)).set_max_lines(1);
        card_plot_ = &card_->add<Label>("", TextRole::Body);
        card_plot_->set_font_size(22.0f).set_color(wnk::render::Color::hex(0xFFFFFFCC)).set_max_lines(200);

        cols_row_ = &add<wnk::ui::Row>(36.0f);
        for (int i = 0; i < 3; ++i) {
            cols_[i] = &cols_row_->add<Column>(8.0f);
            cols_[i]->set_width(Dim::fixed(310.0f));
        }
    }

    void set_data(const runtime::Details &d, const std::vector<std::string> &dubs) {
        card_title_->set_text(present(d.name) ? d.name : std::string("About"));
        std::string genres;
        for (const auto &t : d.tags) genres += (genres.empty() ? "" : "  ·  ") + t;
        card_genres_->set_text(genres);
        card_genres_->set_visible(!genres.empty());
        card_plot_->set_text(present(d.plot) ? d.plot : std::string());
        card_plot_->set_visible(!card_plot_->text().empty());

        for (int i = 0; i < 3; ++i) cols_[i]->clear_children();

        // Column 1: Information
        auto add_col_hdr = [](Column *col, const char *txt) {
            auto &h = col->add<Label>(txt, TextRole::Body);
            h.set_font_size(22.0f).set_bold(true).set_color(home_tokens::kWhite);
        };
        auto add_kv = [](Column *col, const std::string &k, const std::string &v) {
            if (v.empty()) return;
            auto &l = col->add<Label>(k + ":  " + v, TextRole::Small);
            l.set_font_size(20.0f).set_color(wnk::render::Color::hex(0xFFFFFFB3)).set_max_lines(2);
        };

        bool has_info = d.year > 0 || d.duration > 0 || present(d.score) || present(d.content_rating) ||
                        present(d.show_status);
        if (has_info) {
            add_col_hdr(cols_[0], "Information");
            if (d.year > 0) add_kv(cols_[0], "Released", std::to_string(d.year));
            if (d.duration > 0) add_kv(cols_[0], "Runtime", std::to_string(d.duration) + " min");
            if (present(d.score)) add_kv(cols_[0], "Rating", d.score);
            if (present(d.content_rating)) add_kv(cols_[0], "Content Advisory", d.content_rating);
            if (present(d.show_status)) add_kv(cols_[0], "Status", d.show_status);
        }
        cols_[0]->set_visible(has_info);

        // Column 2: Languages (if dubs known)
        if (!dubs.empty()) {
            add_col_hdr(cols_[1], "Languages");
            std::string langs;
            for (const auto &db : dubs) langs += (langs.empty() ? "" : ", ") + db;
            add_kv(cols_[1], "Audio", langs);
        }
        cols_[1]->set_visible(!dubs.empty());
        cols_[2]->set_visible(false);  // Accessibility: omitted unless plugin provides data
        invalidate();
    }

 protected:
    wnk::Size measure_content(Ui &ui, wnk::Size available) override {
        const float w = available.w > 0.0f ? available.w : 1728.0f;
        const float cw = w * 0.58f - 48.0f;
        const float rw = w * 0.42f - 52.0f;
        const wnk::Size csz = card_->measure(ui, {cw, 4000.0f});
        const wnk::Size rsz = cols_row_->measure(ui, {rw, 4000.0f});
        return {w, std::max(csz.h, rsz.h) + 56.0f};
    }

    void layout_content(Ui &ui, const wnk::Rect &c) override {
        const float cw = c.w * 0.58f - 48.0f;
        const float div_x = c.x + c.w * 0.58f;
        const float rw = c.right() - (div_x + 28.0f) - 24.0f;
        const wnk::Size csz = card_->measure(ui, {cw, 4000.0f});
        const wnk::Size rsz = cols_row_->measure(ui, {rw, 4000.0f});
        const float h = std::max(csz.h, rsz.h) + 56.0f;
        card_rect_ = {c.x, c.y, c.w, h};
        div_x_ = div_x;
        card_->layout(ui, {c.x + 28.0f, c.y + 28.0f, cw, csz.h});
        cols_row_->layout(ui, {div_x + 28.0f, c.y + 28.0f, rw, rsz.h});
    }

    void draw(Ui &ui) override {
        auto &r = ui.renderer();
        const bool foc = ui.is_focused(this);
        r.fill_rect(card_rect_, wnk::render::Color::hex(0xEBEDF0FF).with_alpha(0.14f * ui.alpha()),
                    theme::kTileRadius);
        r.stroke_rect(card_rect_, home_tokens::kWhite.with_alpha((foc ? 0.85f : 0.22f) * ui.alpha()),
                      foc ? 2.0f : 1.0f, theme::kTileRadius);
        if (div_x_ > card_rect_.x) {
            r.fill_rect({div_x_, card_rect_.y + 24.0f, 1.0f, std::max(0.0f, card_rect_.h - 48.0f)},
                        home_tokens::kWhite.with_alpha(0.40f * ui.alpha()));
        }
    }

 private:
    Column *card_ = nullptr;
    Label *card_title_ = nullptr;
    Label *card_genres_ = nullptr;
    Label *card_plot_ = nullptr;
    wnk::ui::Row *cols_row_ = nullptr;
    Column *cols_[3] = {};
    wnk::Rect card_rect_{};
    float div_x_ = 0.0f;
};

// ====================================================================================================
// DetailsSectionsView: vertical stack that supports Movie vs TV/Anime section ordering
// ====================================================================================================
class DetailsScreen::DetailsSectionsView : public View {
 public:
    void set_order(std::vector<View *> order) {
        order_ = std::move(order);
        invalidate();
    }

 protected:
    wnk::Size measure_content(Ui &ui, wnk::Size available) override {
        const float w = available.w > 0.0f ? available.w : 1728.0f;
        float h = 0.0f;
        bool any = false;
        for (View *v : order_) {
            if (!v || !v->visible()) continue;
            const wnk::Size sz = v->measure(ui, {w, 10000.0f});
            if (any) h += kSectionGap;
            h += sz.h;
            any = true;
        }
        return {w, h};
    }

    void layout_content(Ui &ui, const wnk::Rect &c) override {
        float y = c.y;
        for (View *v : order_) {
            if (!v || !v->visible()) continue;
            const wnk::Size sz = v->measure(ui, {c.w, 10000.0f});
            v->layout(ui, {c.x, y, c.w, sz.h});
            y += sz.h + kSectionGap;
        }
    }

 private:
    std::vector<View *> order_;
};

// ====================================================================================================
// DetailsScreen
// ====================================================================================================
DetailsScreen::DetailsScreen(app::Services &s, std::string provider, runtime::SearchResult item, bool resume)
    : Screen(item.name), s_(s), provider_(std::move(provider)), item_(std::move(item)), resume_on_load_(resume) {
    name = "details";
    backdrop_ = &add<DetailsBackdropLayer>();
    // Hero gated until final details artwork & title logo are ready (no tile/list poster flash)

    scroll_canvas_ = &add<View>();

    // Hero block
    hero_box_ = &scroll_canvas_->add<View>();

    source_pill_ = &hero_box_->add<PillButton>(provider_, "", PillButton::Style::Glass, [](Ui &) {}, kHeroPillH);
    source_pill_->set_frosted(true).set_focusable(false);

    meta_ = &hero_box_->add<Label>("");
    meta_->set_font_size(24.0f).set_color(home_tokens::kHeroMetaColor).set_max_lines(1);

    plot_ = &hero_box_->add<Label>("");
    plot_->set_font_size(24.0f).set_color(home_tokens::kHeroPlotColor).set_max_lines(4);

    date_dur_ = &hero_box_->add<Label>("");
    date_dur_->set_font_size(21.0f).set_color(wnk::render::Color::hex(0xFFFFFF99)).set_max_lines(1);

    status_ = &hero_box_->add<Label>("");
    status_->set_font_size(22.0f).set_color(home_tokens::kHeroMetaColor).set_max_lines(2);
    status_->set_visible(false);

    loading_ = &hero_box_->add<PillButton>("Loading…", "refresh", PillButton::Style::Glass, [](Ui &) {}, kActionBtnH);
    loading_->set_frosted(true).set_focusable(false);
    loading_->name = "details.loading";

    retry_btn_ = &hero_box_->add<PillButton>("Retry", "refresh", PillButton::Style::Glass,
                                             [this](Ui &ui) {
                                                 retry_btn_->set_visible(false);
                                                 status_->set_visible(false);
                                                 loading_->set_text("Loading…");
                                                 loading_->set_visible(true);
                                                 runtime_retried_ = false;
                                                 load(ui);
                                             },
                                             kActionBtnH);
    retry_btn_->set_frosted(true).set_visible(false);
    retry_btn_->name = "details.retry";

    play_ = &hero_box_->add<PillButton>("Play", "play", PillButton::Style::Primary, [this](Ui &ui) {
        if (is_movie_) {
            play(ui, nullptr);
        } else {
            const auto it = groups_.find(group_);
            size_t idx = 0;
            if (auto rit = remembered_ep_.find(group_); rit != remembered_ep_.end()) idx = rit->second;
            const runtime::Episode *ep =
                (it != groups_.end() && !it->second.empty())
                    ? &it->second[std::min(idx, it->second.size() - 1)]
                    : nullptr;
            play(ui, ep);
        }
    }, kActionBtnH);
    play_->name = "details.play";
    play_->set_glow_enabled(false);
    play_->set_visible(false);

    resume_ = &hero_box_->add<PillButton>("Resume", "play", PillButton::Style::Primary,
                                          [this](Ui &ui) { play_resume(ui); }, kActionBtnH);
    resume_->name = "details.resume";
    resume_->set_glow_enabled(false);
    resume_->set_visible(false);

    bookmark_ = &hero_box_->add<PillButton>("", "plus", PillButton::Style::Glass,
                                            [this](Ui &ui) { open_library_dropdown(ui); }, kCircleBtnSize);
    bookmark_->set_frosted(true);
    bookmark_->accessible_label = "Add to library";
    bookmark_->name = "details.bookmark";

    info_btn_ = &hero_box_->add<PillButton>("", "info", PillButton::Style::Glass,
                                            [this](Ui &ui) {
                                                if (about_section_ && about_section_->visible()) {
                                                    scroll_to_view(about_section_);
                                                    ui.focus(about_section_);
                                                }
                                            },
                                            kCircleBtnSize);
    info_btn_->set_frosted(true);
    info_btn_->accessible_label = "About";
    info_btn_->name = "details.info";

    starring_ = &hero_box_->add<Label>("", TextRole::Small);
    starring_->set_font_size(22.0f).set_color(wnk::render::Color::hex(0xFFFFFFB3)).set_max_lines(2)
        .set_align(Align::End, Align::Start);
    starring_->set_visible(false);

    library_sub_ = s_.library->changed.subscribe([this] { refresh_library(); });

    // Sections container (starts at kHeroBottomPeekY so the first row peeks into the bottom of the hero)
    sections_ = &scroll_canvas_->add<DetailsSectionsView>();
    sections_->set_width(Dim::fixed(1920.0f - kHeroPaddingX * 2.0f));

    ep_controls_row_ = &sections_->add<wnk::ui::Row>(18.0f);
    ep_controls_row_->set_visible(false);
    dub_pill_ = &ep_controls_row_->add<PillButton>("Subbed", "chevron-down", PillButton::Style::Glass,
                                                   [this](Ui &ui) { open_dub_dropdown(ui); }, 52.0f);
    dub_pill_->set_frosted(true).set_visible(false);
    range_pill_ = &ep_controls_row_->add<PillButton>("Episodes 1-50", "chevron-down", PillButton::Style::Glass,
                                                     [this](Ui &ui) { open_range_dropdown(ui); }, 52.0f);
    range_pill_->set_frosted(true).set_visible(false);

    season_rail_ = &sections_->add<EdgeScrollRail>(wnk::Size{170.0f, 54.0f}, 14.0f);
    season_rail_->set_width(Dim::fill());
    season_rail_->set_height(Dim::fixed(78.0f));
    season_rail_->set_content_padding(wnk::ui::Insets{12.0f, 12.0f, 12.0f, 12.0f});
    season_rail_->set_visible(false);

    ep_title_ = &sections_->add<Label>("Episodes");
    ep_title_->set_bold(true).set_font_size(32.0f).set_color(home_tokens::kWhite).set_visible(false);
    episodes_rail_ = &sections_->add<EdgeScrollRail>(wnk::Size{kEpCardW, kEpCardH}, 28.0f);
    episodes_rail_->set_width(Dim::fill());
    episodes_rail_->set_height(Dim::fixed(kEpCardH + 36.0f));
    episodes_rail_->set_visible(false);
    episodes_rail_->on_focus = [this](Ui &, size_t i) { remembered_ep_[group_] = i; };
    episodes_rail_->on_activate = [this](Ui &ui, size_t i) {
        const auto it = groups_.find(group_);
        if (it != groups_.end() && i < it->second.size()) play(ui, &it->second[i]);
    };

    trailers_title_ = &sections_->add<Label>("Trailers & Bonus");
    trailers_title_->set_bold(true).set_font_size(32.0f).set_color(home_tokens::kWhite).set_visible(false);
    trailers_rail_ = &sections_->add<EdgeScrollRail>(wnk::Size{kTrailerCardW, kTrailerCardH}, 28.0f);
    trailers_rail_->set_width(Dim::fill());
    trailers_rail_->set_height(Dim::fixed(kTrailerCardH + 32.0f));
    trailers_rail_->set_visible(false);

    cast_title_ = &sections_->add<Label>("Cast & Crew");
    cast_title_->set_bold(true).set_font_size(32.0f).set_color(home_tokens::kWhite).set_visible(false);
    cast_rail_ = &sections_->add<EdgeScrollRail>(wnk::Size{kCastCardW, kCastCardH}, 24.0f);
    cast_rail_->set_width(Dim::fill());
    cast_rail_->set_height(Dim::fixed(kCastCardH + 28.0f));
    cast_rail_->set_visible(false);
    cast_rail_->name = "details.cast";

    more_title_ = &sections_->add<Label>("Related");
    more_title_->set_bold(true).set_font_size(32.0f).set_color(home_tokens::kWhite).set_visible(false);
    more_rail_ = &sections_->add<EdgeScrollRail>(wnk::Size{theme::kPosterW, theme::kPosterH + 56.0f}, 28.0f);
    more_rail_->set_width(Dim::fill());
    more_rail_->set_height(Dim::fixed(theme::kPosterH + 92.0f));
    more_rail_->set_visible(false);
    more_rail_->on_activate = [this](Ui &ui, size_t i) {
        if (i < details_.recommendations.size()) s_.router->open_details(ui, provider_, details_.recommendations[i]);
    };

    about_section_ = &sections_->add<DetailsAboutSection>();
    about_section_->set_width(Dim::fill());
    about_section_->set_visible(false);

    // Single continuous scroll-linked title (p=0 hero -> p=1 header)
    hero_title_ = &add<DetailsTitleView>();
    hero_title_->set_title(item_.name, {});

    // Shared MorphDropdowns
    library_dropdown_ = &add<DetailsLibraryDropdown>(*bookmark_, [this](Ui &, library::WatchType wt) {
        const library::Show sh = show_info();
        s_.library->update([&](library::Library &lib) { lib.set_watch_type(sh, wt, library::now_ms()); });
    });
    dub_dropdown_ = &add<DetailsOptionDropdown>(*dub_pill_, [this](Ui &, size_t idx) {
        if (idx < dubs_.size()) {
            runtime::EpisodeGroup next{dubs_[idx], group_.season};
            if (!groups_.count(next)) {
                for (const auto &kv : groups_) {
                    if (kv.first.dub == dubs_[idx]) {
                        next = kv.first;
                        break;
                    }
                }
            }
            show_group(next, remembered_ep_.count(next) ? remembered_ep_[next] : 0);
        }
    });
    range_dropdown_ = &add<DetailsOptionDropdown>(*range_pill_, [this](Ui &, size_t idx) {
        const auto it = groups_.find(group_);
        if (it == groups_.end() || it->second.empty()) return;
        const auto rs = runtime::episode_ranges(it->second);
        if (idx < rs.size()) {
            const size_t start = std::min(rs[idx].start, it->second.size() - 1);
            range_pill_->set_text("Episodes " + std::to_string(rs[idx].min_episode) + "-" +
                                  std::to_string(rs[idx].max_episode));
            // Snap immediately with animate=false so CollectionView only realizes [start..start+5], never 0..start!
            episodes_rail_->scroll_to_index(start, false);
            remembered_ep_[group_] = start;
            pending_range_focus_ = start;
        }
    });
    range_dropdown_->set_on_open_changed([this](bool open) {
        if (!open && pending_range_focus_) {
            const size_t idx = *pending_range_focus_;
            pending_range_focus_.reset();
            if (Ui *u = this->ui()) episodes_rail_->focus_index(*u, idx);
        }
    });
}

DetailsScreen::~DetailsScreen() {
    if (request_ != 0) s_.runtime->cancel(request_);
}

void DetailsScreen::on_show(Ui &ui) {
    Screen::on_show(ui);
    if (!loaded_ && request_ == 0) {
        if (bookmark_ && bookmark_->visible()) ui.focus(bookmark_);
        load(ui);
    } else if (loaded_) {
        refresh_library();
        if (scroll_p_ < 0.45f) {
            if (resume_->visible()) ui.focus(resume_);
            else if (play_->visible()) ui.focus(play_);
            else ui.focus(bookmark_);
        }
    }
}

void DetailsScreen::on_hide(Ui &ui) {
    Screen::on_hide(ui);
}

void DetailsScreen::layout_content(Ui &ui, const wnk::Rect &c) {
    backdrop_->layout(ui, c);
    scroll_canvas_->layout(ui, c);

    // Hero layout at p=0
    hero_box_->layout(ui, {c.x + kHeroPaddingX, c.y + 140.0f, c.w - kHeroPaddingX * 2.0f, kHeroBottomPeekY - 160.0f});
    const float hx = c.x + kHeroPaddingX;
    const float hmaxw = 960.0f;
    float hy = kHeroBottomPeekY - 34.0f;

    // Layout bottom-up from above the peek row so everything stays cleanly anchored above kHeroBottomPeekY
    const float btn_y = hy - kActionBtnH;
    float bx = hx;
    if (loading_->visible()) {
        const wnk::Size ls = loading_->measure(ui, {400.0f, kActionBtnH});
        loading_->layout(ui, {bx, btn_y, ls.w, kActionBtnH});
        bx += ls.w + 18.0f;
    }
    if (retry_btn_->visible()) {
        const wnk::Size rts = retry_btn_->measure(ui, {300.0f, kActionBtnH});
        retry_btn_->layout(ui, {bx, btn_y, rts.w, kActionBtnH});
        bx += rts.w + 18.0f;
    }
    if (resume_->visible()) {
        const wnk::Size rs = resume_->measure(ui, {420.0f, kActionBtnH});
        resume_->layout(ui, {bx, btn_y, rs.w, kActionBtnH});
        bx += rs.w + 18.0f;
    }
    if (play_->visible()) {
        const wnk::Size ps = play_->measure(ui, {420.0f, kActionBtnH});
        play_->layout(ui, {bx, btn_y, ps.w, kActionBtnH});
        bx += ps.w + 18.0f;
    }
    bookmark_->layout(ui, {bx, btn_y, kCircleBtnSize, kCircleBtnSize});
    bx += kCircleBtnSize + 16.0f;
    info_btn_->layout(ui, {bx, btn_y, kCircleBtnSize, kCircleBtnSize});

    // Starring on bottom-right
    if (starring_->visible()) {
        const wnk::Size ss = starring_->measure(ui, {540.0f, 80.0f});
        starring_->layout(ui, {c.right() - kHeroPaddingX - ss.w, btn_y + (kActionBtnH - ss.h) * 0.5f, ss.w, ss.h});
    }

    float y_cur = btn_y - 22.0f;
    if (status_->visible()) {
        const wnk::Size ssz = status_->measure(ui, {hmaxw, 60.0f});
        y_cur -= ssz.h;
        status_->layout(ui, {hx, y_cur, hmaxw, ssz.h});
        y_cur -= 12.0f;
    }
    if (!date_dur_->text().empty()) {
        const wnk::Size dds = date_dur_->measure(ui, {hmaxw, 32.0f});
        y_cur -= dds.h;
        date_dur_->layout(ui, {hx, y_cur, hmaxw, dds.h});
        y_cur -= 10.0f;
    }
    if (!plot_->text().empty()) {
        const wnk::Size pls = plot_->measure(ui, {hmaxw, 130.0f});
        y_cur -= pls.h;
        plot_->layout(ui, {hx, y_cur, hmaxw, pls.h});
        y_cur -= 14.0f;
    }
    if (!meta_->text().empty()) {
        const wnk::Size ms = meta_->measure(ui, {hmaxw, 36.0f});
        y_cur -= ms.h;
        meta_->layout(ui, {hx, y_cur, hmaxw, ms.h});
        y_cur -= 14.0f;
    }
    // Reserve fixed title slot in hero at p=0 (DetailsTitleView interpolates from hero to top header)
    const float title_h = 110.0f;
    hero_title_->set_hero_origin(hx, y_cur, hmaxw);
    y_cur -= (title_h + 14.0f);
    const wnk::Size sp = source_pill_->measure(ui, {300.0f, kHeroPillH});
    source_pill_->layout(ui, {hx, y_cur - kHeroPillH, sp.w, kHeroPillH});

    // Sections below hero
    const wnk::Size sec_sz = sections_->measure(ui, {c.w - kHeroPaddingX * 2.0f, 10000.0f});
    sections_->layout(ui, {c.x + kHeroPaddingX, kHeroBottomPeekY, c.w - kHeroPaddingX * 2.0f, sec_sz.h});
    max_scroll_ = std::max(0.0f, (kHeroBottomPeekY + sec_sz.h + 80.0f) - c.h);
    scroll_target_ = std::clamp(scroll_target_, 0.0f, max_scroll_);
    scroll_y_ = std::clamp(scroll_y_, 0.0f, max_scroll_);

    hero_title_->layout(ui, c);

    library_dropdown_->layout(ui, c);
    dub_dropdown_->layout(ui, c);
    range_dropdown_->layout(ui, c);
}

void DetailsScreen::update(Ui &ui, float dt) {
    Screen::update(ui, dt);
    const float k = 1.0f - std::exp(-11.0f * dt);
    scroll_y_ += (scroll_target_ - scroll_y_) * k;
    if (std::abs(scroll_target_ - scroll_y_) < 0.25f) scroll_y_ = scroll_target_;

    scroll_canvas_->set_translation({0.0f, -scroll_y_});
    scroll_p_ = std::clamp(scroll_y_ / kScrollBlurDist, 0.0f, 1.0f);
    backdrop_->set_blur_progress(std::clamp(scroll_y_ / 440.0f, 0.0f, 1.0f));
    hero_title_->set_scroll_state(scroll_y_, kHeroBottomPeekY - scroll_y_);

    const float hero_fade = 1.0f - smoothstep01(0.0f, home_tokens::kHeroFadeEndP, scroll_p_);
    hero_box_->set_opacity(hero_fade);
    hero_box_->set_translation({0.0f, -scroll_p_ * home_tokens::kHeroDetailsShiftY});
    const bool hero_interactive = (scroll_p_ < 0.45f) || (scroll_target_ < 1.0f);
    play_->set_enabled(hero_interactive && play_->visible());
    resume_->set_enabled(hero_interactive && resume_->visible());
    retry_btn_->set_enabled(hero_interactive && retry_btn_->visible());
    bookmark_->set_enabled(hero_interactive);
    info_btn_->set_enabled(hero_interactive);
    if (!hero_interactive && !any_dropdown_open() && ui.focused() && hero_box_->is_ancestor_of(ui.focused())) {
        focus_first_section(ui);
    }
}

bool DetailsScreen::any_dropdown_open() const {
    return (library_dropdown_ && library_dropdown_->is_open()) || (dub_dropdown_ && dub_dropdown_->is_open()) ||
           (range_dropdown_ && range_dropdown_->is_open());
}

void DetailsScreen::scroll_to_view(View *v) {
    if (!v || !v->visible()) return;
    const float desired = v->frame().y - kSectionTargetY;
    scroll_target_ = std::clamp(desired, 0.0f, max_scroll_);
}

void DetailsScreen::scroll_to_hero(Ui &ui) {
    scroll_target_ = 0.0f;
    play_->set_enabled(play_->visible());
    resume_->set_enabled(resume_->visible());
    retry_btn_->set_enabled(retry_btn_->visible());
    bookmark_->set_enabled(true);
    info_btn_->set_enabled(true);
    if (resume_->visible()) ui.focus(resume_);
    else if (play_->visible()) ui.focus(play_);
    else if (retry_btn_->visible()) ui.focus(retry_btn_);
    else ui.focus(bookmark_);
}

void DetailsScreen::focus_first_section(Ui &ui) {
    if (ep_controls_row_->visible()) {
        if (dub_pill_->visible() && ui.focus(dub_pill_)) return;
        if (range_pill_->visible() && ui.focus(range_pill_)) return;
    }
    if (season_rail_->visible() && season_rail_->count() > 0) {
        if (season_rail_->focus_index(ui, season_rail_->focused_index())) return;
    }
    if (!is_movie_ && episodes_rail_->visible() && episodes_rail_->count() > 0) {
        if (episodes_rail_->focus_index(ui, episodes_rail_->focused_index())) return;
    }
    if (is_movie_ && cast_rail_->visible() && cast_rail_->count() > 0) {
        if (cast_rail_->focus_index(ui, cast_rail_->focused_index())) return;
    }
    if (trailers_rail_->visible() && trailers_rail_->count() > 0) {
        if (trailers_rail_->focus_index(ui, trailers_rail_->focused_index())) return;
    }
    if (cast_rail_->visible() && cast_rail_->count() > 0) {
        if (cast_rail_->focus_index(ui, cast_rail_->focused_index())) return;
    }
    if (more_rail_->visible() && more_rail_->count() > 0) {
        if (more_rail_->focus_index(ui, more_rail_->focused_index())) return;
    }
    if (about_section_->visible()) ui.focus(about_section_);
}

void DetailsScreen::on_descendant_focused(Ui &ui, View *, View *focused) {
    if (ui.focus_source() == FocusSource::Pointer || any_dropdown_open() || !focused) return;
    if (focused == hero_box_ || hero_box_->is_ancestor_of(focused)) {
        scroll_target_ = 0.0f;
        return;
    }
    if (focused == sections_ || sections_->is_ancestor_of(focused)) {
        if (max_scroll_ <= 0.0f) {
            const wnk::Size sec_sz = sections_->measure(ui, {1920.0f - kHeroPaddingX * 2.0f, 10000.0f});
            max_scroll_ = std::max(0.0f, (kHeroBottomPeekY + sec_sz.h + 80.0f) - 1080.0f);
            sections_->layout(ui, {kHeroPaddingX, kHeroBottomPeekY, 1920.0f - kHeroPaddingX * 2.0f, sec_sz.h});
        }
        View *target = focused;
        while (target && target->parent() != sections_) target = target->parent();
        if (target) {
            const bool in_ep_block = (target == ep_controls_row_ || target == season_rail_ ||
                                      (!is_movie_ && target == episodes_rail_));
            float blk_top = target->frame().y;
            float blk_bot = target->frame().y + target->frame().h;
            if (in_ep_block) {
                blk_top = 1e9f;
                blk_bot = -1e9f;
                for (View *v : {static_cast<View *>(ep_controls_row_), static_cast<View *>(season_rail_),
                                static_cast<View *>(episodes_rail_)}) {
                    if (v && v->visible()) {
                        blk_top = std::min(blk_top, v->frame().y);
                        blk_bot = std::max(blk_bot, v->frame().y + v->frame().h);
                    }
                }
            }
            const float top_margin = 130.0f;
            const float bottom_margin = 72.0f;
            const float avail_h = 1080.0f - top_margin - bottom_margin;
            const float view_top = scroll_target_ + top_margin;
            const float view_bot = scroll_target_ + 1080.0f - bottom_margin;
            if (blk_bot - blk_top <= avail_h) {
                if (blk_top < view_top) {
                    scroll_target_ = std::clamp(blk_top - top_margin, 0.0f, max_scroll_);
                } else if (blk_bot > view_bot) {
                    scroll_target_ = std::clamp(blk_bot - (1080.0f - bottom_margin), 0.0f, max_scroll_);
                }
            } else {
                const float t_top = target->frame().y;
                const float t_bot = target->frame().y + target->frame().h;
                if (t_top < view_top) {
                    scroll_target_ = std::clamp(t_top - top_margin, 0.0f, max_scroll_);
                } else if (t_bot > view_bot) {
                    scroll_target_ = std::clamp(t_bot - (1080.0f - bottom_margin), 0.0f, max_scroll_);
                }
            }
        }
    }
}

bool DetailsScreen::on_action(Ui &ui, const wnk::input::ActionEvent &e) {
    if (e.phase == wnk::input::Phase::Release) return false;
    if (e.action == wnk::input::Action::Back) {
        if (library_dropdown_ && library_dropdown_->is_open()) {
            library_dropdown_->close_morph(ui);
            return true;
        }
        if (dub_dropdown_ && dub_dropdown_->is_open()) {
            dub_dropdown_->close_morph(ui);
            return true;
        }
        if (range_dropdown_ && range_dropdown_->is_open()) {
            range_dropdown_->close_morph(ui);
            return true;
        }
        if (scroll_target_ > 1.0f) {
            scroll_to_hero(ui);
            return true;
        }
    }
    if (any_dropdown_open()) return false;

    const bool is_dpad = (e.action == wnk::input::Action::Up || e.action == wnk::input::Action::Down ||
                          e.action == wnk::input::Action::Left || e.action == wnk::input::Action::Right ||
                          e.action == wnk::input::Action::Confirm);
    if (is_dpad) {
        View *foc = ui.focused();
        if (foc == nullptr || !is_ancestor_of(foc) || !foc->visible() || !foc->enabled()) {
            if (scroll_p_ < 0.45f) scroll_to_hero(ui);
            else focus_first_section(ui);
            return true;
        }
        if (e.action == wnk::input::Action::Down || e.action == wnk::input::Action::Up) {
            std::vector<View *> nav_secs;
            nav_secs.push_back(hero_box_);
            if (ep_controls_row_->visible() && (dub_pill_->visible() || range_pill_->visible())) {
                nav_secs.push_back(ep_controls_row_);
            }
            if (season_rail_->visible() && season_rail_->count() > 0) nav_secs.push_back(season_rail_);
            if (!is_movie_ && episodes_rail_->visible() && episodes_rail_->count() > 0) nav_secs.push_back(episodes_rail_);
            if (is_movie_) {
                if (cast_rail_->visible() && cast_rail_->count() > 0) nav_secs.push_back(cast_rail_);
                if (trailers_rail_->visible() && trailers_rail_->count() > 0) nav_secs.push_back(trailers_rail_);
            } else {
                if (trailers_rail_->visible() && trailers_rail_->count() > 0) nav_secs.push_back(trailers_rail_);
                if (cast_rail_->visible() && cast_rail_->count() > 0) nav_secs.push_back(cast_rail_);
            }
            if (more_rail_->visible() && more_rail_->count() > 0) nav_secs.push_back(more_rail_);
            if (about_section_->visible()) nav_secs.push_back(about_section_);

            size_t cur = 0;
            for (size_t i = 0; i < nav_secs.size(); ++i) {
                if (nav_secs[i] == foc || nav_secs[i]->is_ancestor_of(foc)) {
                    cur = i;
                    break;
                }
            }
            if (e.action == wnk::input::Action::Down && cur + 1 < nav_secs.size()) {
                View *nxt = nav_secs[cur + 1];
                if (nxt == ep_controls_row_) {
                    ui.focus(dub_pill_->visible() ? static_cast<View *>(dub_pill_) : static_cast<View *>(range_pill_));
                } else if (auto *rail = dynamic_cast<EdgeScrollRail *>(nxt)) {
                    rail->focus_index(ui, rail->focused_index());
                } else {
                    ui.focus(nxt);
                }
                return true;
            }
            if (e.action == wnk::input::Action::Up && cur > 0) {
                View *prv = nav_secs[cur - 1];
                if (prv == hero_box_) {
                    scroll_to_hero(ui);
                } else if (prv == ep_controls_row_) {
                    ui.focus(dub_pill_->visible() ? static_cast<View *>(dub_pill_) : static_cast<View *>(range_pill_));
                } else if (auto *rail = dynamic_cast<EdgeScrollRail *>(prv)) {
                    rail->focus_index(ui, rail->focused_index());
                } else {
                    ui.focus(prv);
                }
                return true;
            }
        }
    }
    return Screen::on_action(ui, e);
}

bool DetailsScreen::on_wheel(Ui &, float notches) {
    if (any_dropdown_open()) return true;  // lock page scroll while a dropdown is open
    scroll_target_ = std::clamp(scroll_target_ - notches * 120.0f, 0.0f, max_scroll_);
    return true;
}

namespace {
struct CachedDetailsEntry {
    runtime::Details details;
};
std::map<std::string, CachedDetailsEntry> &details_cache() {
    static std::map<std::string, CachedDetailsEntry> cache;
    return cache;
}
}  // namespace

void DetailsScreen::load(Ui &ui) {
    load_start_ms_ = ui.now_ms();
    retry_btn_->set_visible(false);
    const std::string cache_key = provider_ + "|" + item_.url;
    if (auto it = details_cache().find(cache_key); it != details_cache().end()) {
        loaded_ = true;
        details_ = it->second.details;
        WNK_LOGI(kCat, "details cache hit: %s (%zu episodes)", cache_key.c_str(), details_.episodes.size());
        show(ui);
        return;
    }
    if (s_.plugins->provider(provider_) == nullptr && s_.plugins->loading()) {
        loading_->set_text("Loading " + provider_ + "…");
        if (!waiting_plugins_) {
            waiting_plugins_ = true;
            plugins_sub_ = s_.plugins_changed.subscribe([this] {
                if (s_.plugins->provider(provider_) == nullptr && s_.plugins->loading()) return;
                if (Ui *u = this->ui(); u != nullptr && !loaded_ && request_ == 0) load(*u);
            });
        }
        return;
    }
    if (s_.plugins->provider(provider_) == nullptr) {
        loading_->set_visible(false);
        status_->set_text(provider_ + " is not loaded. Install or enable its plugin in Settings › Extensions.");
        status_->set_visible(true);
        return;
    }
    auto details = std::make_shared<runtime::Details>();
    auto episodes = std::make_shared<std::vector<runtime::Episode>>();
    auto got = std::make_shared<bool>(false);
    request_ = s_.runtime->request(
        {{"op", "details"}, {"provider", provider_}, {"url", item_.url}, {"limit", 100000}, {"timeout", "240"}},
        core::guarded(life_.weak(), [this, details, episodes, got](const nlohmann::json &e) {
            const std::string ev = e.value("event", "");
            if (ev == "details") {
                *details = runtime::parse_details(e);
                *got = true;
                if (!summary_shown_) {
                    summary_shown_ = true;
                    details_ = *details;
                    if (Ui *u = this->ui()) show_summary(*u);
                }
            } else if (ev == "episode") {
                episodes->push_back(runtime::parse_episode(e));
            }
        }),
        core::guarded(life_.weak(), [this, details, episodes, got, cache_key](bool ok, const std::string &error) {
            request_ = 0;
            if (!*got) {
                const double elapsed = this->ui() ? (this->ui()->now_ms() - load_start_ms_) : 0.0;
                WNK_LOGW(kCat, "details failed after %.0f ms: %s", elapsed, error.c_str());
                if ((error == "plugin runtime stopped" || error == "request did not finish in time") &&
                    !runtime_retried_) {
                    runtime_retried_ = true;
                    loading_->set_text("Retrying…");
                    loading_->set_visible(true);
                    if (error == "plugin runtime stopped") {
                        plugins_sub_ = s_.plugins_changed.subscribe([this] {
                            if (s_.plugins->provider(provider_) == nullptr) return;
                            if (Ui *u = this->ui(); u != nullptr && !loaded_ && request_ == 0) {
                                plugins_sub_ = {};
                                load(*u);
                            }
                        });
                    } else if (Ui *u = this->ui()) {
                        load(*u);
                    }
                    return;
                }
                loading_->set_visible(false);
                status_->set_text(error.empty() ? "This item could not be loaded." : "Could not load: " + error);
                status_->set_visible(true);
                retry_btn_->set_visible(true);
                if (Ui *u = this->ui()) u->focus(retry_btn_);
                return;
            }
            if (!ok) WNK_LOGW(kCat, "details ended early: %s", error.c_str());
            loaded_ = true;
            details_ = std::move(*details);
            details_.episodes = std::move(*episodes);
            details_cache()[cache_key] = {details_};
            if (Ui *u = this->ui()) show(*u);
        }));
}

void DetailsScreen::show_summary(Ui &ui) {
    const runtime::Details &d = details_;
    is_movie_ = d.is_movie(item_.type);
    const std::string title_txt = present(d.name) ? d.name : item_.name;
    hero_title_->set_title(title_txt, present(d.logo_url) ? d.logo_url : std::string());

    std::string meta;
    auto add_meta = [&meta](const std::string &s) {
        if (!present(s)) return;
        if (!meta.empty()) meta += "  ·  ";
        meta += s;
    };
    add_meta(is_movie_ ? "Movie" : (present(d.type) ? d.type : "Series"));
    for (size_t i = 0; i < std::min<size_t>(3, d.tags.size()); ++i) add_meta(d.tags[i]);
    if (present(d.content_rating)) add_meta(d.content_rating);
    if (present(d.score)) add_meta("★ " + d.score);
    meta_->set_text(meta);
    plot_->set_text(present(d.plot) ? d.plot : std::string());

    std::string dd;
    if (d.year > 0) dd = std::to_string(d.year);
    if (d.duration > 0) dd += (dd.empty() ? "" : "  ·  ") + std::to_string(d.duration) + " min";
    if (present(d.show_status)) dd += (dd.empty() ? "" : "  ·  ") + d.show_status;
    if (d.coming_soon) dd += (dd.empty() ? "" : "  ·  ") + std::string("Coming soon");
    date_dur_->set_text(dd);

    const std::string art = !d.background_url.empty() ? d.background_url
                          : !d.poster_url.empty()     ? d.poster_url
                                                      : item_.poster_url;
    // Hero gated: keep backdrop hidden until final details arrive in show()
    if (!is_movie_) {
        loading_->set_text("Loading episodes…");
        loading_->set_visible(true);
    }
    (void)ui;
}

std::string DetailsScreen::season_label(int season) const {
    for (const auto &s : details_.seasons) {
        if (s.season == season && present(s.name)) return s.name;
    }
    return season > 0 ? "Season " + std::to_string(season) : "Episodes";
}

void DetailsScreen::rebuild_sections_order() {
    if (is_movie_) {
        sections_->set_order(
            {cast_title_, cast_rail_, trailers_title_, trailers_rail_, more_title_, more_rail_, about_section_});
    } else {
        sections_->set_order({ep_controls_row_, season_rail_, ep_title_, episodes_rail_, trailers_title_,
                              trailers_rail_, cast_title_, cast_rail_, more_title_, more_rail_, about_section_});
    }
}

void DetailsScreen::show(Ui &ui) {
    const runtime::Details &d = details_;
    const double elapsed = ui.now_ms() - load_start_ms_;
    WNK_LOGI(kCat,
             "details raw (%.0f ms): provider=%s type='%s' item_type='%s' episodes=%zu seasons=%zu actors=%zu "
             "bg='%s' poster='%s' logo='%s' data_url=%s",
             elapsed, provider_.c_str(), d.type.c_str(), item_.type.c_str(), d.episodes.size(), d.seasons.size(),
             d.actors.size(), d.background_url.c_str(), d.poster_url.c_str(), d.logo_url.c_str(),
             d.data_url.empty() ? "empty" : "present");
    for (size_t i = 0; i < std::min<size_t>(3, d.actors.size()); ++i) {
        WNK_LOGI(kCat, "details actor[%zu]: name='%s' image='%s' role='%s'", i, d.actors[i].name.c_str(),
                 d.actors[i].image.c_str(), d.actors[i].role.c_str());
    }

    is_movie_ = d.is_movie(item_.type);
    const std::string title_txt = present(d.name) ? d.name : item_.name;
    hero_title_->set_title(title_txt, present(d.logo_url) ? d.logo_url : std::string());

    std::string meta;
    auto add_meta = [&meta](const std::string &s) {
        if (!present(s)) return;
        if (!meta.empty()) meta += "  ·  ";
        meta += s;
    };
    add_meta(is_movie_ ? "Movie" : (present(d.type) ? d.type : "Series"));
    for (size_t i = 0; i < std::min<size_t>(3, d.tags.size()); ++i) add_meta(d.tags[i]);
    if (present(d.content_rating)) add_meta(d.content_rating);
    if (present(d.score)) add_meta("★ " + d.score);
    meta_->set_text(meta);

    plot_->set_text(present(d.plot) ? d.plot : std::string());

    std::string dd;
    if (d.year > 0) dd = std::to_string(d.year);
    if (d.duration > 0) dd += (dd.empty() ? "" : "  ·  ") + std::to_string(d.duration) + " min";
    if (present(d.show_status)) dd += (dd.empty() ? "" : "  ·  ") + d.show_status;
    if (d.coming_soon) dd += (dd.empty() ? "" : "  ·  ") + std::string("Coming soon");
    date_dur_->set_text(dd);

    const std::string art = !d.background_url.empty() ? d.background_url
                          : !d.poster_url.empty()     ? d.poster_url
                                                      : item_.poster_url;
    backdrop_->set_url(art);

    if (net::TmdbService::is_enabled_for(s_.settings, provider_) && !d.name.empty()) {
        const std::string tkey = provider_ + "|" + item_.url;
        if (tmdb_applied_key_ != tkey) {
            tmdb_applied_key_ = tkey;
            runtime::SearchResult q_item = item_;
            if (q_item.name.empty()) q_item.name = d.name;
            if (q_item.year <= 0 && d.year > 0) q_item.year = d.year;
            net::TmdbService::shared().resolve(
                s_.http, s_.settings, nullptr, provider_, q_item, is_movie_, life_.weak(),
                [this, tkey](std::optional<runtime::Details> td) {
                    if (!td) return;
                    if (!td->background_url.empty()) details_.background_url = td->background_url;
                    if (!td->poster_url.empty()) details_.poster_url = td->poster_url;
                    if (!td->logo_url.empty()) details_.logo_url = td->logo_url;
                    if (!td->plot.empty()) details_.plot = td->plot;
                    if (!td->tags.empty()) details_.tags = td->tags;
                    if (td->duration > 0) details_.duration = td->duration;
                    if (!td->score.empty()) details_.score = td->score;
                    if (td->year > 0) details_.year = td->year;
                    if (!td->actors.empty()) details_.actors = td->actors;
                    WNK_LOGI(kCat, "tmdb applied to details: provider=%s title='%s' bg=%d logo=%d actors=%zu",
                             provider_.c_str(), details_.name.c_str(),
                             details_.background_url.empty() ? 0 : 1, details_.logo_url.empty() ? 0 : 1,
                             details_.actors.size());
                    if (Ui *u = this->ui()) show(*u);
                });
        }
    }

    // Build episode groups ONLY when not a movie
    groups_.clear();
    dubs_.clear();
    seasons_.clear();
    if (!is_movie_ && !d.episodes.empty()) {
        groups_ = runtime::group_episodes(d.episodes);
        std::set<std::string> dub_set;
        std::set<int> season_set;
        for (const auto &kv : groups_) {
            if (!kv.first.dub.empty()) dub_set.insert(kv.first.dub);
            season_set.insert(kv.first.season);
        }
        dubs_.assign(dub_set.begin(), dub_set.end());
        seasons_.assign(season_set.begin(), season_set.end());
    }

    const bool episodic = !is_movie_ && !groups_.empty();
    const bool has_movie_playable = is_movie_ && !d.movie_data().empty();

    status_->set_text(d.coming_soon && !episodic && !has_movie_playable ? "Not available yet." : "");
    status_->set_visible(!status_->text().empty());
    loading_->set_visible(false);
    play_->set_visible(episodic || has_movie_playable);

    // Season tabs & Sub/Dub dropdown
    if (episodic) {
        group_ = groups_.begin()->first;
        const bool show_seasons = seasons_.size() > 1;
        season_rail_->set_visible(show_seasons);
        if (show_seasons) {
            season_rail_->set_items(seasons_.size(), [this](Ui &, size_t i) -> std::unique_ptr<View> {
                if (i >= seasons_.size()) return nullptr;
                const int sn = seasons_[i];
                auto b = std::make_unique<PillButton>(
                    season_label(sn), "", PillButton::Style::Ghost,
                    [this, sn](Ui &) {
                        runtime::EpisodeGroup next{group_.dub, sn};
                        if (!groups_.count(next)) {
                            for (const auto &kv : groups_) {
                                if (kv.first.season == sn) {
                                    next = kv.first;
                                    break;
                                }
                            }
                        }
                        show_group(next, remembered_ep_.count(next) ? remembered_ep_[next] : 0);
                    },
                    52.0f);
                b->set_glow_enabled(false);
                b->set_selected(sn == group_.season);
                b->name = "details.season." + std::to_string(sn);
                return b;
            });
        } else {
            season_rail_->set_items(0, {});
        }
        dub_pill_->set_visible(dubs_.size() > 1);
        ep_title_->set_visible(true);
        episodes_rail_->set_visible(true);
        show_group(group_, 0);
    } else {
        season_rail_->set_items(0, {});
        season_rail_->set_visible(false);
        dub_pill_->set_visible(false);
        range_pill_->set_visible(false);
        ep_controls_row_->set_visible(false);
        ep_title_->set_visible(false);
        episodes_rail_->set_visible(false);
        if (has_movie_playable) {
            const auto pos = s_.library->get().view_pos(provider_, d.movie_data());
            const bool can_resume = pos && pos->position_ms > 5000 &&
                                    (pos->duration_ms <= 0 || library::visual_progress(*pos) < 0.90f);
            play_->set_text(can_resume ? "Resume" : "Play");
        }
    }

    // Starring (bottom-right)
    if (!d.actors.empty()) {
        std::string names;
        for (size_t i = 0; i < std::min<size_t>(4, d.actors.size()); ++i) {
            names += (names.empty() ? "" : ", ") + d.actors[i].name;
        }
        starring_->set_text("Starring " + names);
        starring_->set_visible(true);
    } else {
        starring_->set_visible(false);
    }

    // Trailers
    try {
        const bool show_trailers = !d.trailers.empty();
        trailers_title_->set_visible(show_trailers);
        trailers_rail_->set_visible(show_trailers);
        if (show_trailers) {
            trailers_rail_->set_items(d.trailers.size(), [this, art](Ui &, size_t i) -> std::unique_ptr<View> {
                if (i >= details_.trailers.size()) return nullptr;
                return std::make_unique<DetailsTrailerCard>(
                    "Trailer " + std::to_string(i + 1), art, [this, i, art](Ui &u) {
                        if (i >= details_.trailers.size()) return;
                        app::PlayTarget t;
                        t.provider = provider_;
                        t.show = show_info();
                        t.is_trailer = true;
                        t.title = "Trailer · " + (present(details_.name) ? details_.name : item_.name);
                        t.poster_url = art;
                        t.details_url = !details_.url.empty() ? details_.url : item_.url;
                        t.data = details_.trailers[i];
                        s_.router->open_sources(u, t);
                    });
            });
        }
    } catch (const std::exception &ex) {
        WNK_LOGW(kCat, "details trailers section error: %s", ex.what());
        trailers_title_->set_visible(false);
        trailers_rail_->set_visible(false);
    }

    // Cast & Crew (Amendment A: EdgeScrollRail pointer edge stepping)
    try {
        const bool show_cast = s_.settings->get_bool(settings::kShowCast, true) && !d.actors.empty();
        cast_title_->set_visible(show_cast);
        cast_rail_->set_visible(show_cast);
        cast_rail_->set_items(show_cast ? d.actors.size() : 0, [this](Ui &, size_t i) -> std::unique_ptr<View> {
            if (i >= details_.actors.size()) return nullptr;
            return std::make_unique<DetailsCastCard>(details_.actors[i]);
        });
    } catch (const std::exception &ex) {
        WNK_LOGW(kCat, "details cast section error: %s", ex.what());
        cast_title_->set_visible(false);
        cast_rail_->set_visible(false);
    }

    // Related
    try {
        const bool show_more = !d.recommendations.empty();
        more_title_->set_visible(show_more);
        more_rail_->set_visible(show_more);
        more_rail_->set_items(show_more ? d.recommendations.size() : 0, [this](Ui &, size_t i) -> std::unique_ptr<View> {
            if (i >= details_.recommendations.size()) return nullptr;
            const auto &it = details_.recommendations[i];
            return std::make_unique<PosterCard>(it.name, it.poster_url,
                                                it.year > 0 ? std::to_string(it.year) : std::string());
        });
    } catch (const std::exception &ex) {
        WNK_LOGW(kCat, "details related section error: %s", ex.what());
        more_title_->set_visible(false);
        more_rail_->set_visible(false);
    }

    // About & Information
    static_cast<DetailsAboutSection *>(about_section_)->set_data(d, dubs_);
    about_section_->set_visible(true);

    rebuild_sections_order();
    refresh_library();
    invalidate();

    if (resume_on_load_) {
        resume_on_load_ = false;
        if (resume_->visible()) {
            ui.focus(resume_);
            play_resume(ui);
            return;
        }
        if (is_movie_ && play_->visible()) {
            ui.focus(play_);
            play(ui, nullptr);
            return;
        }
    }
    if (resume_->visible()) ui.focus(resume_);
    else if (play_->visible()) ui.focus(play_);
    else ui.focus(bookmark_);
}

void DetailsScreen::show_group(const runtime::EpisodeGroup &g, size_t focus_idx) {
    group_ = g;
    if (dub_pill_->visible() && !g.dub.empty()) {
        dub_pill_->set_text(g.dub);
    }
    for (size_t i = 0; i < seasons_.size(); ++i) {
        if (View *cell = season_rail_->cell(i)) {
            static_cast<PillButton *>(cell)->set_selected(seasons_[i] == g.season);
        }
    }

    const auto it = groups_.find(g);
    if (it == groups_.end() || it->second.empty()) {
        episodes_rail_->set_items(0, {});
        return;
    }
    const auto &eps = it->second;

    // Amendment B: Episode range dropdown ONLY when flat list (no seasons) AND > 50 episodes
    const bool show_range = seasons_.size() <= 1 && eps.size() > 50;
    range_pill_->set_visible(show_range);
    if (show_range) {
        const auto rs = runtime::episode_ranges(eps);
        if (!rs.empty()) {
            range_pill_->set_text("Episodes " + std::to_string(rs[0].min_episode) + "-" +
                                  std::to_string(rs[0].max_episode));
        }
    }
    ep_controls_row_->set_visible(dub_pill_->visible() || range_pill_->visible());

    const std::string fallback = !details_.background_url.empty() ? details_.background_url : details_.poster_url;
    episodes_rail_->set_items(eps.size(), [this, g, fallback](Ui &, size_t i) -> std::unique_ptr<View> {
        const auto git = groups_.find(g);
        if (git == groups_.end() || i >= git->second.size()) return nullptr;
        const auto &ep = git->second[i];
        const auto p = s_.library->get().view_pos(provider_, ep.data);
        const float prog = p ? library::visual_progress(*p) : 0.0f;
        return std::make_unique<DetailsEpisodeCard>(ep, fallback, prog, [this, g, i](Ui &u) {
            const auto click_it = groups_.find(g);
            if (click_it != groups_.end() && i < click_it->second.size()) play(u, &click_it->second[i]);
        });
    });
    if (focus_idx < eps.size()) {
        episodes_rail_->scroll_to_index(focus_idx, false);
    }

    const auto &first = eps.front();
    play_->set_text(seasons_.size() > 1 || first.season > 0
                        ? "Play S" + std::to_string(first.season) + " E" + std::to_string(first.episode)
                        : "Play E" + std::to_string(first.episode));
    refresh_library();
}

void DetailsScreen::play(Ui &ui, const runtime::Episode *ep) {
    app::PlayTarget t;
    t.provider = provider_;
    t.title = present(details_.name) ? details_.name : item_.name;
    t.poster_url = !details_.poster_url.empty() ? details_.poster_url : item_.poster_url;
    t.details_url = !details_.url.empty() ? details_.url : item_.url;
    t.show = show_info();
    if (!is_movie_ && ep != nullptr) {
        const auto it = groups_.find(group_);
        if (it != groups_.end()) {
            bool after = false;
            for (const auto &e : it->second) {
                if (after) t.queue.push_back(episode_ref(e));
                if (!after && (&e == ep || e.data == ep->data)) {
                    after = true;
                    t.index = t.episodes.size();
                }
                t.episodes.push_back(episode_ref(e));
            }
        }
        t.data = ep->data;
        t.season = ep->season;
        t.episode = ep->episode;
        t.subtitle = (ep->season > 0 ? "S" + std::to_string(ep->season) + " · " : std::string()) + "E" +
                     std::to_string(ep->episode) + (present(ep->name) ? " " + ep->name : std::string());
    } else {
        // Movie (including CNC verse / NetMirror single-episode wrapped movies): no E1/S1 labels
        t.data = details_.movie_data();
        t.season = 0;
        t.episode = 0;
        t.subtitle.clear();
    }
    if (t.data.empty()) {
        ui.toast("Nothing to play for this item.");
        return;
    }
    s_.router->open_sources(ui, t);
}

library::Show DetailsScreen::show_info() const {
    library::Show sh;
    sh.provider = provider_;
    sh.url = !details_.url.empty() ? details_.url : item_.url;
    sh.name = present(details_.name) ? details_.name : item_.name;
    sh.type = is_movie_ ? "Movie" : (!details_.type.empty() ? details_.type : item_.type);
    sh.poster_url = !details_.poster_url.empty() ? details_.poster_url : item_.poster_url;
    sh.year = details_.year > 0 ? details_.year : item_.year;
    return sh;
}

library::EpisodeRef DetailsScreen::episode_ref(const runtime::Episode &ep) {
    std::string name = (ep.season > 0 ? "S" + std::to_string(ep.season) + " · " : std::string()) + "E" +
                       std::to_string(ep.episode) + (present(ep.name) ? " " + ep.name : std::string());
    return {ep.data, name, ep.season, ep.episode};
}

void DetailsScreen::refresh_library() {
    const library::Library &lib = s_.library->get();
    const library::Show sh = show_info();
    const library::WatchType wt = lib.watch_type(sh.provider, sh.url);
    bookmark_->set_icon(wt == library::WatchType::None ? "plus" : "check");
    bookmark_->accessible_label =
        (wt == library::WatchType::None ? "Add to library" : library::watch_type_label(wt));
    // Resume pill: series only (movies show "Resume" directly on the Play pill)
    const auto r = loaded_ && !is_movie_ && !groups_.empty() ? lib.resume(sh.provider, sh.url) : std::nullopt;
    resume_->set_visible(r.has_value());
    if (r) {
        resume_->set_text("Resume " +
                          (r->episode.season > 0 ? "S" + std::to_string(r->episode.season) + " " : std::string()) +
                          "E" + std::to_string(r->episode.episode));
    }
    if (loaded_ && is_movie_ && !details_.movie_data().empty()) {
        const auto pos = lib.view_pos(provider_, details_.movie_data());
        const bool can_resume = pos && pos->position_ms > 5000 &&
                                (pos->duration_ms <= 0 || library::visual_progress(*pos) < 0.90f);
        play_->set_text(can_resume ? "Resume" : "Play");
    }
}

void DetailsScreen::play_resume(Ui &ui) {
    const auto r = s_.library->get().resume(provider_, show_info().url);
    if (!r) return;
    for (const auto &kv : groups_) {
        for (const auto &e : kv.second) {
            if (e.data != r->episode.data) continue;
            group_ = kv.first;
            play(ui, &e);
            return;
        }
    }
    ui.toast("That episode is no longer listed by " + provider_ + ".");
}

void DetailsScreen::open_library_dropdown(Ui &ui) {
    const library::Show sh = show_info();
    const library::WatchType cur = s_.library->get().watch_type(sh.provider, sh.url);
    library_dropdown_->open(ui, sh.name, cur);
}

void DetailsScreen::open_dub_dropdown(Ui &ui) {
    size_t sel = 0;
    for (size_t i = 0; i < dubs_.size(); ++i) {
        if (dubs_[i] == group_.dub) {
            sel = i;
            break;
        }
    }
    dub_dropdown_->open(ui, dubs_, sel);
}

void DetailsScreen::open_range_dropdown(Ui &ui) {
    const auto it = groups_.find(group_);
    if (it == groups_.end()) return;
    const auto rs = runtime::episode_ranges(it->second);
    std::vector<std::string> labels;
    labels.reserve(rs.size());
    size_t sel = 0;
    const size_t cur_ep = episodes_rail_->focused_index();
    for (size_t i = 0; i < rs.size(); ++i) {
        labels.push_back("Episodes " + std::to_string(rs[i].min_episode) + "-" + std::to_string(rs[i].max_episode));
        if (cur_ep >= rs[i].start && cur_ep < rs[i].start + rs[i].length) sel = i;
    }
    range_dropdown_->open(ui, labels, sel);
}

}  // namespace csweb::ui
