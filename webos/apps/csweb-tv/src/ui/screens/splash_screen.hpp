// SPDX-License-Identifier: GPL-3.0-or-later
//
// Launch splash: pure-black (#000000) overlay that renders splash_first.png immediately, streams
// the infinite ping-pong WebP frame-by-frame (~4.3 MB RAM), and dismisses instantly when Hero is
// confirmed (or SPLASH_MAX_MS safety cap fires).
#pragma once

#include "wnk/async/async.hpp"
#include "wnk/render/renderer.hpp"
#include "wnk/ui/ui.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace csweb::ui {

class SplashScreen : public wnk::ui::View {
 public:
    static constexpr double kSplashMaxMs = 10000.0;  // SPLASH_MAX_MS safety net
    static constexpr bool kDebugTiming = true;       // set false to disable launch timing logs

    SplashScreen(wnk::async::WorkerPool &pool, wnk::async::MainDispatcher &main,
                 std::function<bool()> is_data_ready, std::function<void(wnk::ui::Ui &)> done);
    ~SplashScreen() override;
    bool on_action(wnk::ui::Ui &ui, const wnk::input::ActionEvent &e) override;

 protected:
    void update(wnk::ui::Ui &ui, float dt) override;
    void draw(wnk::ui::Ui &ui) override;

 private:
    struct Anim;
    std::unique_ptr<Anim> anim_;

    std::function<bool()> is_data_ready_;
    std::function<void(wnk::ui::Ui &)> done_;
    double elapsed_ms_ = 0;

    wnk::render::Renderer *renderer_ = nullptr;
    wnk::render::TextureId still_tex_ = wnk::render::kNoTexture;
    int still_w_ = 0;
    int still_h_ = 0;
    std::vector<uint8_t> still_rgba_;

    wnk::render::TextureId anim_tex_ = wnk::render::kNoTexture;
    wnk::async::Lifetime life_;
};

}  // namespace csweb::ui
