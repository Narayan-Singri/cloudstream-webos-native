// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/splash_screen.hpp"

#include "ui/theme/theme.hpp"
#include "ui/widgets/icons.hpp"

#include "wnk/log.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>

namespace csweb::ui {

using namespace wnk::ui;

namespace {
constexpr const char *kCat = "splash";
constexpr theme::Color kSplashBg = theme::Color::hex(0x000000FF);

std::string read_asset(const char *rel) {
    std::string path = asset_url(rel);
    if (path.rfind("file://", 0) == 0) path = path.substr(7);
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
}  // namespace

SplashScreen::SplashScreen(wnk::async::WorkerPool &pool, wnk::async::MainDispatcher &main,
                           std::function<bool()> is_data_ready, std::function<void(Ui &)> done)
    : is_data_ready_(std::move(is_data_ready)), done_(std::move(done)) {
    name = "splash";
    set_width(Dim::fill()).set_height(Dim::fill());
    set_focusable(true);
    set_focus_ring(false);
    set_background(kSplashBg);

    if (kDebugTiming) WNK_LOGI(kCat, "timing: splash shown");

    // Synchronously decode the exact first frame (~10ms) so it paints immediately with zero box.
    const std::string still_bytes = read_asset("brand/splash_first.png");
    if (!still_bytes.empty()) {
        auto dec = wnk::image::decode_image(still_bytes, 960, 548);
        if (dec.error == wnk::image::ImageError::None && dec.image) {
            still_w_ = dec.image->width;
            still_h_ = dec.image->height;
            still_rgba_ = std::move(dec.image->pixels);
        }
    }

    // Asynchronously decode the animated WebP on a worker thread (never uses ImageView placeholder).
    wnk::async::run_then_post<std::shared_ptr<const wnk::image::ImageRGBA>>(
        pool, main, life_.weak(), {},
        [](const wnk::async::CancellationToken &) -> std::shared_ptr<const wnk::image::ImageRGBA> {
            const std::string bytes = read_asset("brand/splash.webp");
            if (bytes.empty()) return nullptr;
            auto dec = wnk::image::decode_image(bytes, 960, 548);
            return dec.error == wnk::image::ImageError::None ? dec.image : nullptr;
        },
        [this](std::shared_ptr<const wnk::image::ImageRGBA> img) {
            if (img && img->width > 0 && img->height > 0) {
                anim_img_ = std::move(img);
                anim_frame_ = 0;
                uploaded_frame_ = SIZE_MAX;
                frame_accum_ms_ = 0;
            }
        });
}

SplashScreen::~SplashScreen() {
    if (renderer_ != nullptr) {
        if (still_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(still_tex_);
        if (anim_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(anim_tex_);
    }
}

bool SplashScreen::on_action(Ui &, const wnk::input::ActionEvent &) {
    return true;  // swallow remote keys while splash is active
}

void SplashScreen::update(Ui &ui, float dt) {
    View::update(ui, dt);
    const double step_ms = std::min(dt, 0.1f) * 1000.0;
    elapsed_ms_ += step_ms;

    // Advance animated WebP frames and hold cleanly on the final frame.
    if (anim_img_ && !anim_img_->more_frames.empty()) {
        const size_t total = 1 + anim_img_->more_frames.size();
        if (anim_frame_ + 1 < total) {
            frame_accum_ms_ += step_ms;
            const int delay = anim_frame_ < anim_img_->delays_ms.size() ? std::max(20, anim_img_->delays_ms[anim_frame_]) : 90;
            if (frame_accum_ms_ >= delay) {
                frame_accum_ms_ -= delay;
                ++anim_frame_;
            }
        }
    }

    const bool ready = is_data_ready_ && is_data_ready_();
    if (ready && !data_logged_) {
        data_logged_ = true;
        if (kDebugTiming) WNK_LOGI(kCat, "timing: data ready at %.0f ms", elapsed_ms_);
    }

    if (!fading_) {
        const bool min_ok = elapsed_ms_ >= kSplashMinMs;
        const bool max_hit = elapsed_ms_ >= kSplashMaxMs;
        if ((min_ok && ready) || max_hit) {
            fading_ = true;
            fade_.start(0.0f, 1.0f, ui.now_ms(), kFadeMs);
            if (kDebugTiming) WNK_LOGI(kCat, "timing: transition start at %.0f ms (ready=%d)", elapsed_ms_, ready ? 1 : 0);
        }
    }

    if (fading_) {
        const float t = fade_.value(ui.now_ms());
        set_opacity(1.0f - t);
        if (fade_.done(ui.now_ms()) && done_) {
            if (kDebugTiming) WNK_LOGI(kCat, "timing: transition end at %.0f ms", elapsed_ms_);
            auto done = std::move(done_);
            done_ = nullptr;
            done(ui);
        }
    }
}

void SplashScreen::draw(Ui &ui) {
    auto &r = ui.renderer();
    if (renderer_ != &r) {
        if (renderer_ != nullptr) {
            if (still_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(still_tex_);
            if (anim_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(anim_tex_);
        }
        renderer_ = &r;
        still_tex_ = wnk::render::kNoTexture;
        anim_tex_ = wnk::render::kNoTexture;
        uploaded_frame_ = SIZE_MAX;
    }

    const wnk::Rect f = frame();
    const float w = 960.0f, h = 548.0f;
    const wnk::Rect dst{f.x + (f.w - w) * 0.5f, f.y + (f.h - h) * 0.5f, w, h};

    if (anim_img_) {
        if (uploaded_frame_ != anim_frame_) {
            const uint8_t *px = anim_frame_ == 0
                                    ? anim_img_->pixels.data()
                                    : anim_img_->more_frames[anim_frame_ - 1].data();
            if (anim_tex_ == wnk::render::kNoTexture ||
                !r.update_texture(anim_tex_, anim_img_->width, anim_img_->height, px)) {
                if (anim_tex_ != wnk::render::kNoTexture) r.destroy_texture(anim_tex_);
                anim_tex_ = r.create_texture(anim_img_->width, anim_img_->height, px);
            }
            uploaded_frame_ = anim_frame_;
        }
        if (anim_tex_ != wnk::render::kNoTexture) {
            r.draw_image(anim_tex_, dst, ui.fade(wnk::render::kWhite));
            return;
        }
    }

    if (still_tex_ == wnk::render::kNoTexture && !still_rgba_.empty()) {
        still_tex_ = r.create_texture(still_w_, still_h_, still_rgba_.data());
    }
    if (still_tex_ != wnk::render::kNoTexture) {
        r.draw_image(still_tex_, dst, ui.fade(wnk::render::kWhite));
    }
}

}  // namespace csweb::ui
