// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/splash_screen.hpp"

#include "ui/theme/theme.hpp"
#include "ui/widgets/icons.hpp"

#include "wnk/image/image.hpp"
#include "wnk/log.hpp"

#include <webp/demux.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <sstream>

namespace csweb::ui {

using namespace wnk::ui;

namespace {
constexpr const char *kCat = "splash";
constexpr theme::Color kSplashBg = theme::Color::hex(0x000000FF);
constexpr float kSplashW = 880.0f;
constexpr float kSplashH = 448.0f;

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

struct SplashScreen::Anim {
    std::string bytes;
    WebPAnimDecoder *dec = nullptr;
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;
    int prev_ts = 0;
    int delay_ms = 50;
    double accum_ms = 0;
    bool dirty = false;

    ~Anim() {
        if (dec != nullptr) WebPAnimDecoderDelete(dec);
    }

    bool init(std::string raw) {
        bytes = std::move(raw);
        WebPAnimDecoderOptions opts;
        if (!WebPAnimDecoderOptionsInit(&opts)) return false;
        opts.color_mode = MODE_RGBA;
        const WebPData data{reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size()};
        dec = WebPAnimDecoderNew(&data, &opts);
        if (dec == nullptr) return false;
        WebPAnimInfo info{};
        if (!WebPAnimDecoderGetInfo(dec, &info) || info.canvas_width == 0 || info.canvas_height == 0) return false;
        width = static_cast<int>(info.canvas_width);
        height = static_cast<int>(info.canvas_height);
        rgba.resize(static_cast<size_t>(width) * height * 4);
        return step_frame();
    }

    bool step_frame() {
        if (dec == nullptr) return false;
        if (!WebPAnimDecoderHasMoreFrames(dec)) {
            WebPAnimDecoderReset(dec);
            prev_ts = 0;
        }
        uint8_t *buf = nullptr;
        int ts = 0;
        if (!WebPAnimDecoderGetNext(dec, &buf, &ts) || buf == nullptr) return false;
        std::memcpy(rgba.data(), buf, rgba.size());
        delay_ms = std::max(20, ts - prev_ts);
        prev_ts = ts;
        dirty = true;
        return true;
    }
};

SplashScreen::SplashScreen(wnk::async::WorkerPool &pool, wnk::async::MainDispatcher &main,
                           std::function<bool()> is_data_ready, std::function<void(Ui &)> done)
    : is_data_ready_(std::move(is_data_ready)), done_(std::move(done)) {
    name = "splash";
    set_width(Dim::fill()).set_height(Dim::fill());
    set_focusable(true);
    set_focus_ring(false);
    set_background(kSplashBg);

    if (kDebugTiming) WNK_LOGI(kCat, "timing: loader shown");

    // Synchronously decode the exact first frame (~8ms) so it paints immediately with zero box.
    const std::string still_bytes = read_asset("brand/splash_first.png");
    if (!still_bytes.empty()) {
        auto dec = wnk::image::decode_image(still_bytes, 880, 448);
        if (dec.error == wnk::image::ImageError::None && dec.image) {
            still_w_ = dec.image->width;
            still_h_ = dec.image->height;
            still_rgba_ = std::move(dec.image->pixels);
        }
    }

    // Stream-decode the ping-pong WebP on a worker thread (~4.3 MB RAM instead of 397 MB).
    wnk::async::run_then_post<std::unique_ptr<Anim>>(
        pool, main, life_.weak(), {},
        [](const wnk::async::CancellationToken &) -> std::unique_ptr<Anim> {
            std::string bytes = read_asset("brand/splash.webp");
            if (bytes.empty()) return nullptr;
            auto a = std::make_unique<Anim>();
            return a->init(std::move(bytes)) ? std::move(a) : nullptr;
        },
        [this](std::unique_ptr<Anim> a) {
            if (a) anim_ = std::move(a);
        });
}

SplashScreen::~SplashScreen() {
    if (renderer_ != nullptr) {
        if (still_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(still_tex_);
        if (anim_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(anim_tex_);
    }
}

bool SplashScreen::on_action(Ui &, const wnk::input::ActionEvent &) {
    return true;  // swallow remote keys while loader is active
}

void SplashScreen::update(Ui &ui, float dt) {
    View::update(ui, dt);
    const double step_ms = std::min(dt, 0.1f) * 1000.0;
    elapsed_ms_ += step_ms;

    if (anim_) {
        anim_->accum_ms += step_ms;
        if (anim_->accum_ms >= anim_->delay_ms) {
            anim_->accum_ms -= anim_->delay_ms;
            anim_->step_frame();
        }
    }

    const bool ready = is_data_ready_ && is_data_ready_();
    const bool max_hit = elapsed_ms_ >= kSplashMaxMs;
    if ((ready || max_hit) && done_) {
        if (kDebugTiming) WNK_LOGI(kCat, "timing: loader removed at %.0f ms (ready=%d)", elapsed_ms_, ready ? 1 : 0);
        auto done = std::move(done_);
        done_ = nullptr;
        done(ui);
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
        if (anim_) anim_->dirty = true;
    }

    const wnk::Rect f = frame();
    const wnk::Rect dst{f.x + (f.w - kSplashW) * 0.5f, f.y + (f.h - kSplashH) * 0.5f, kSplashW, kSplashH};

    if (anim_) {
        if (anim_->dirty) {
            if (anim_tex_ == wnk::render::kNoTexture ||
                !r.update_texture(anim_tex_, anim_->width, anim_->height, anim_->rgba.data())) {
                if (anim_tex_ != wnk::render::kNoTexture) r.destroy_texture(anim_tex_);
                anim_tex_ = r.create_texture(anim_->width, anim_->height, anim_->rgba.data());
            }
            anim_->dirty = false;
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
