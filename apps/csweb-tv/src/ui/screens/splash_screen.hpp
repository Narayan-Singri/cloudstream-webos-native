// SPDX-License-Identifier: GPL-3.0-or-later
//
// Launch splash: pure-black overlay that renders splash_first.png immediately, decodes
// splash.webp asynchronously with zero grey placeholder box, holds the final frame until
// SPLASH_MIN_MS + Home readiness (capped at SPLASH_MAX_MS), then cross-fades out over Home.
#pragma once

#include "wnk/async/async.hpp"
#include "wnk/image/image.hpp"
#include "wnk/render/renderer.hpp"
#include "wnk/ui/anim.hpp"
#include "wnk/ui/ui.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace csweb::ui {

class SplashScreen : public wnk::ui::View {
 public:
    static constexpr double kSplashMinMs = 4500.0;  // SPLASH_MIN_MS
    static constexpr double kSplashMaxMs = 8000.0;  // SPLASH_MAX_MS
    static constexpr double kFadeMs = 600.0;        // cross-fade duration
    static constexpr bool kDebugTiming = true;      // set false to disable launch timing logs

    SplashScreen(wnk::async::WorkerPool &pool, wnk::async::MainDispatcher &main,
                 std::function<bool()> is_data_ready, std::function<void(wnk::ui::Ui &)> done);
    ~SplashScreen() override;
    bool on_action(wnk::ui::Ui &ui, const wnk::input::ActionEvent &e) override;

 protected:
    void update(wnk::ui::Ui &ui, float dt) override;
    void draw(wnk::ui::Ui &ui) override;

 private:
    std::function<bool()> is_data_ready_;
    std::function<void(wnk::ui::Ui &)> done_;
    double elapsed_ms_ = 0;
    bool fading_ = false;
    bool data_logged_ = false;
    wnk::ui::Tween fade_;

    wnk::render::Renderer *renderer_ = nullptr;
    wnk::render::TextureId still_tex_ = wnk::render::kNoTexture;
    int still_w_ = 0;
    int still_h_ = 0;
    std::vector<uint8_t> still_rgba_;

    std::shared_ptr<const wnk::image::ImageRGBA> anim_img_;
    wnk::render::TextureId anim_tex_ = wnk::render::kNoTexture;
    size_t anim_frame_ = 0;
    size_t uploaded_frame_ = SIZE_MAX;
    double frame_accum_ms_ = 0;

    wnk::async::Lifetime life_;
};

}  // namespace csweb::ui
