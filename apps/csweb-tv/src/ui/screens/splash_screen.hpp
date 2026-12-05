// SPDX-License-Identifier: GPL-3.0-or-later
//
// Launch splash: plain pure-black background playing the crisp 960x548 liquid-glass cloud animation.
#pragma once

#include "app/router.hpp"

#include "wnk/render/renderer.hpp"
#include "wnk/ui/navigation.hpp"

#include <cstdint>
#include <functional>
#include <vector>

namespace csweb::ui {

class SplashScreen : public wnk::ui::Screen {
 public:
    static constexpr float kSeconds = 2.0f;
    explicit SplashScreen(std::function<void(wnk::ui::Ui &)> done);
    ~SplashScreen() override;
    bool on_back(wnk::ui::Ui &ui) override;

 protected:
    void update(wnk::ui::Ui &ui, float dt) override;
    void draw_over(wnk::ui::Ui &ui) override;

 private:
    std::function<void(wnk::ui::Ui &)> done_;
    float elapsed_ = 0;
    wnk::render::Renderer *renderer_ = nullptr;
    wnk::render::TextureId still_tex_ = wnk::render::kNoTexture;
    int still_w_ = 0;
    int still_h_ = 0;
    std::vector<uint8_t> still_rgba_;
};

}  // namespace csweb::ui
