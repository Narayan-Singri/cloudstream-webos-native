// SPDX-License-Identifier: GPL-3.0-or-later
//
// Launch splash: plain pure-black background streaming the liquid-glass cloud MP4 frame-by-frame
// into a single GPU texture (~2.1 MB RAM, freed on close).
#pragma once

#include "app/router.hpp"

#include "wnk/render/renderer.hpp"
#include "wnk/ui/navigation.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace csweb::ui {

class SplashScreen : public wnk::ui::Screen {
 public:
    static constexpr float kSeconds = 2.6f;
    explicit SplashScreen(std::function<void(wnk::ui::Ui &)> done);
    ~SplashScreen() override;
    bool on_back(wnk::ui::Ui &ui) override;

 protected:
    void update(wnk::ui::Ui &ui, float dt) override;
    void draw(wnk::ui::Ui &ui) override;

 private:
    struct Decoder;
    std::unique_ptr<Decoder> dec_;
    std::function<void(wnk::ui::Ui &)> done_;
    float elapsed_ = 0;
    double next_frame_s_ = 0;
    wnk::render::Renderer *renderer_ = nullptr;
    wnk::render::TextureId texture_ = wnk::render::kNoTexture;
    int tex_w_ = 0;
    int tex_h_ = 0;
    bool tex_dirty_ = false;
    std::vector<uint8_t> rgba_;
};

}  // namespace csweb::ui
