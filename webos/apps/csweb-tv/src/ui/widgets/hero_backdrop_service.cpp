// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/widgets/hero_backdrop_service.hpp"

#include "ui/theme/home_tokens.hpp"
#include "ui/theme/theme.hpp"

#include "wnk/log.hpp"

#include <algorithm>
#include <set>

namespace csweb::ui {

namespace {
constexpr const char *kCat = "csweb";
constexpr double kWatchdogDelayMs = 500.0;

void draw_scrim_ramp(wnk::ui::Ui &ui, const wnk::Rect &rect, float a0, float a1, bool horizontal) {
    auto &r = ui.renderer();
    const int steps = 16;
    const wnk::render::Color black = theme::Color::hex(0x000000FF);
    if (horizontal) {
        const float sw = rect.w / static_cast<float>(steps);
        for (int i = 0; i < steps; ++i) {
            const float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(steps);
            const float a = a0 + (a1 - a0) * t;
            if (a > 0.002f) r.fill_rect({rect.x + sw * i, rect.y, sw + 0.6f, rect.h}, ui.fade(black.with_alpha(a)));
        }
    } else {
        const float sh = rect.h / static_cast<float>(steps);
        for (int i = 0; i < steps; ++i) {
            const float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(steps);
            const float a = a0 + (a1 - a0) * t;
            if (a > 0.002f) r.fill_rect({rect.x, rect.y + sh * i, rect.w, sh + 0.6f}, ui.fade(black.with_alpha(a)));
        }
    }
}
}  // namespace

HeroBackdropService &HeroBackdropService::shared() {
    static HeroBackdropService instance;
    return instance;
}

HeroBackdropService::Slot &HeroBackdropService::ensure_slot(const std::string &url, double now_ms) {
    auto it = slots_.find(url);
    if (it != slots_.end() && it->second.state != SlotState::Failed) {
        return it->second;
    }
    Slot &s = slots_[url];
    if (s.ticket != 0 && glass::images()) {
        glass::images()->cancel(s.ticket);
        s.ticket = 0;
    }
    s.url = url;
    s.state = SlotState::Loading;
    s.load_start_ms = now_ms;
    s.sharp.reset();
    s.blur.reset();
    s.blur_src = std::make_unique<glass::BlurSource>();
    s.blur_src->set_url(url);

    if (auto *imgs = glass::images()) {
        s.ticket = imgs->request({url, 1920, 1080}, life_.weak(), [this, url](wnk::image::ImageResult r) {
            auto sit = slots_.find(url);
            if (sit == slots_.end()) return;
            Slot &slot = sit->second;
            slot.ticket = 0;
            if (r.error != wnk::image::ImageError::None || !r.image || r.image->width <= 0 || r.image->height <= 0) {
                slot.state = SlotState::Failed;
                WNK_LOGW(kCat, "backdrop-svc: sharp load failed for %s", url.c_str());
                if (url == target_url_) {
                    settled_ = true;
                    if (on_failed_) on_failed_(url);
                }
                return;
            }
            slot.sharp = r.image;
            slot.state = SlotState::Ready;
            if (slot.blur_src && slot.blur_src->image()) slot.blur = slot.blur_src->image();
            if (url == target_url_) try_commit(slot.load_start_ms);
        });
    } else {
        s.state = SlotState::Failed;
    }
    return s;
}

void HeroBackdropService::prefetch(const std::string &url, double now_ms) {
    if (url.empty()) return;
    ensure_slot(url, now_ms);
}

uint64_t HeroBackdropService::set_target(const std::string &url, const std::vector<std::string> &keep_urls,
                                         double now_ms, CommitFn on_commit, FailedFn on_failed) {
    ++token_;
    target_url_ = url;
    keep_urls_ = keep_urls;
    if (!url.empty() && std::find(keep_urls_.begin(), keep_urls_.end(), url) == keep_urls_.end()) {
        keep_urls_.push_back(url);
    }
    on_commit_ = std::move(on_commit);
    on_failed_ = std::move(on_failed);

    if (url.empty()) {
        settled_ = true;
        watchdog_pending_ = false;
        release_unused_except(keep_urls_);
        return token_;
    }

    // Re-selecting the exact same already-committed URL commits immediately without waiting for a load event.
    if (committed_.url == url && committed_.sharp && committed_.blur) {
        committed_.token = token_;
        settled_ = true;
        watchdog_pending_ = true;
        commit_ms_ = now_ms;
        release_unused_except(keep_urls_);
        if (on_commit_) on_commit_(committed_, false);
        return token_;
    }

    settled_ = false;
    Slot &s = ensure_slot(url, now_ms);
    if (s.state == SlotState::Ready && s.blur_src && s.blur_src->image()) {
        s.blur = s.blur_src->image();
        try_commit(now_ms);
    }
    return token_;
}

void HeroBackdropService::try_commit(double now_ms) {
    if (target_url_.empty()) return;
    auto it = slots_.find(target_url_);
    if (it == slots_.end()) return;
    Slot &s = it->second;
    if (s.state != SlotState::Ready || !s.sharp) return;
    if (!s.blur && s.blur_src && s.blur_src->image()) s.blur = s.blur_src->image();
    if (!s.blur || s.blur->width <= 0) return;  // wait until BOTH sharp & blur are ready for atomic commit

    const bool first_paint = (committed_.url.empty() || !committed_.sharp);
    committed_.token = token_;
    committed_.url = target_url_;
    committed_.sharp = s.sharp;
    committed_.blur = s.blur;
    settled_ = true;
    commit_ms_ = now_ms;
    watchdog_pending_ = true;

    WNK_LOGI(kCat, "backdrop-svc: atomic commit token=%llu url=%s first=%d (%dx%d)",
             static_cast<unsigned long long>(token_), target_url_.c_str(), first_paint ? 1 : 0,
             s.sharp->width, s.sharp->height);

    // Release unused slots ONLY after the commit is final.
    release_unused_except(keep_urls_);

    if (on_commit_) on_commit_(committed_, !first_paint);
}

void HeroBackdropService::release_unused_except(const std::vector<std::string> &keep_urls) {
    std::set<std::string> keep(keep_urls.begin(), keep_urls.end());
    if (!committed_.url.empty()) keep.insert(committed_.url);
    if (!target_url_.empty()) keep.insert(target_url_);
    for (auto it = slots_.begin(); it != slots_.end();) {
        if (!keep.count(it->first)) {
            if (it->second.ticket != 0 && glass::images()) glass::images()->cancel(it->second.ticket);
            it = slots_.erase(it);
        } else {
            ++it;
        }
    }
}

void HeroBackdropService::tick(double now_ms) {
    for (auto &[u, s] : slots_) {
        if (s.state == SlotState::Ready && !s.blur && s.blur_src && s.blur_src->image()) {
            s.blur = s.blur_src->image();
        }
    }
    if (!settled_ && !target_url_.empty()) {
        auto it = slots_.find(target_url_);
        if (it != slots_.end()) {
            Slot &s = it->second;
            if (s.state == SlotState::Loading && s.load_start_ms > 0.0 &&
                (now_ms - s.load_start_ms) >= home_tokens::kHeroDecodeTimeoutMs) {
                WNK_LOGW(kCat, "backdrop-svc: decode timeout (>3s) for %s", target_url_.c_str());
                if (s.ticket != 0 && glass::images()) {
                    glass::images()->cancel(s.ticket);
                    s.ticket = 0;
                }
                s.state = SlotState::Failed;
                settled_ = true;
                if (on_failed_) on_failed_(target_url_);
            } else if (s.state == SlotState::Ready && s.blur) {
                try_commit(now_ms);
            }
        }
    }
    if (watchdog_pending_ && commit_ms_ > 0.0 && (now_ms - commit_ms_) >= kWatchdogDelayMs) {
        watchdog_pending_ = false;
        check_invariant(now_ms, "post-commit-500ms");
    }
}

void HeroBackdropService::check_invariant(double now_ms, const char *reason) {
    if (target_url_.empty()) return;
    const bool ok = (committed_.url == target_url_ && committed_.sharp && committed_.sharp->width > 0 &&
                     committed_.blur && committed_.blur->width > 0);
    if (ok) return;
    if (!settled_) return;  // still loading normally
    WNK_LOGW(kCat, "backdrop-svc: watchdog (%s) healed missing backdrop for %s", reason, target_url_.c_str());
    slots_.erase(target_url_);
    settled_ = false;
    ensure_slot(target_url_, now_ms);
}

// ---- SharedBlurredBackdropView ---------------------------------------------------------------------
SharedBlurredBackdropView::SharedBlurredBackdropView() {
    set_width(wnk::ui::Dim::fill());
    set_height(wnk::ui::Dim::fill());
}

SharedBlurredBackdropView::~SharedBlurredBackdropView() {
    if (renderer_ != nullptr && tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(tex_);
}

void SharedBlurredBackdropView::update(wnk::ui::Ui &ui, float) {
    HeroBackdropService::shared().tick(ui.now_ms());
}

void SharedBlurredBackdropView::draw(wnk::ui::Ui &ui) {
    const wnk::Rect f = frame();
    auto &r = ui.renderer();
    const auto &c = HeroBackdropService::shared().committed();
    if (c.blur && c.blur->width > 0) {
        if (c.blur->id != tex_blur_id_) {
            if (renderer_ != nullptr && tex_ != wnk::render::kNoTexture) r.destroy_texture(tex_);
            renderer_ = &r;
            tex_blur_id_ = c.blur->id;
            blur_img_ = c.blur;
            tex_ = r.create_texture(c.blur->width, c.blur->height, c.blur->rgba.data());
        }
        if (tex_ != wnk::render::kNoTexture) {
            const float os = home_tokens::kHeroBlurOverscan;
            const wnk::Rect bd{f.x - f.w * (os - 1.0f) * 0.5f, f.y - f.h * (os - 1.0f) * 0.5f, f.w * os, f.h * os};
            r.draw_image(tex_, bd, ui.fade(home_tokens::kWhite));
            // Match Home's scrolled (p=1) legibility scrims so text is crisp over bright posters.
            const wnk::render::Color black = theme::Color::hex(0x000000FF);
            r.fill_rect(f, ui.fade(black.with_alpha(home_tokens::kSharedBlurBaseScrimAlpha)));
            draw_scrim_ramp(ui, {f.x, f.y, f.w * 0.58f, f.h}, home_tokens::kSharedBlurLeftScrimAlpha, 0.0f, true);
            const float bh = f.h * 0.52f;
            draw_scrim_ramp(ui, {f.x, f.y + f.h - bh, f.w, bh}, 0.0f, home_tokens::kSharedBlurBottomScrimAlpha, false);
            glass::publish(ui, {blur_img_, f, 0.35f, 0.45f, 0.25f, false});
            return;
        }
    }
    r.fill_rect(f, ui.fade(theme::kBackground));
}

}  // namespace csweb::ui
