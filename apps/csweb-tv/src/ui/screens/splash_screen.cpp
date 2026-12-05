// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/splash_screen.hpp"

#include "ui/theme/theme.hpp"
#include "ui/widgets/icons.hpp"

#include "wnk/image/image.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>

namespace csweb::ui {

using namespace wnk::ui;

SplashScreen::SplashScreen(std::function<void(Ui &)> done) : Screen("CloudStream"), done_(std::move(done)) {
    name = "splash";
    set_background(theme::Color::hex(0x000000FF));

    // Decode the still frame synchronously (~10ms) so we cover ImageView's grey loading box
    // during the first ~0.35s while splash.webp decodes asynchronously.
    std::string path = asset_url("brand/splash_first.png");
    if (path.rfind("file://", 0) == 0) path = path.substr(7);
    std::ifstream in(path, std::ios::binary);
    if (in) {
        std::ostringstream ss;
        ss << in.rdbuf();
        auto dec = wnk::image::decode_image(ss.str(), 960, 548);
        if (dec.error == wnk::image::ImageError::None && dec.image) {
            still_w_ = dec.image->width;
            still_h_ = dec.image->height;
            still_rgba_ = std::move(dec.image->pixels);
        }
    }

    auto &col = add<Column>(0);
    col.set_width(Dim::fill()).set_height(Dim::fill());
    col.set_justify(Align::Center);
    auto &anim = col.add<ImageView>(asset_url("brand/splash.webp"));
    anim.set_fit(ImageFit::Contain);
    anim.set_size(960, 548);
    anim.set_align(Align::Center, Align::Center);
}

SplashScreen::~SplashScreen() {
    if (renderer_ != nullptr && still_tex_ != wnk::render::kNoTexture) {
        renderer_->destroy_texture(still_tex_);
    }
}

bool SplashScreen::on_back(Ui &) { return true; }

void SplashScreen::update(Ui &ui, float dt) {
    Screen::update(ui, dt);
    if (!done_) return;
    elapsed_ += std::min(dt, 0.1f);  // the first frames carry the start-up time
    if (elapsed_ >= kSeconds) {
        auto done = std::move(done_);
        done_ = nullptr;
        done(ui);
    }
}

void SplashScreen::draw_over(Ui &ui) {
    if (elapsed_ >= 0.70f || still_rgba_.empty()) return;
    auto &r = ui.renderer();
    const wnk::Rect f = frame();
    r.fill_rect(f, ui.fade(theme::Color::hex(0x000000FF)), 0);
    if (renderer_ != &r) {
        if (renderer_ != nullptr && still_tex_ != wnk::render::kNoTexture) renderer_->destroy_texture(still_tex_);
        renderer_ = &r;
        still_tex_ = r.create_texture(still_w_, still_h_, still_rgba_.data());
    }
    if (still_tex_ != wnk::render::kNoTexture) {
        const float w = 960.0f, h = 548.0f;
        r.draw_image(still_tex_, {f.x + (f.w - w) * 0.5f, f.y + (f.h - h) * 0.5f, w, h}, ui.fade(wnk::render::kWhite));
    }
}

}  // namespace csweb::ui
