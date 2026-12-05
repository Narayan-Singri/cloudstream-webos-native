// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/splash_screen.hpp"

#include "ui/theme/theme.hpp"
#include "ui/widgets/icons.hpp"

#include <algorithm>

namespace csweb::ui {

using namespace wnk::ui;

SplashScreen::SplashScreen(std::function<void(Ui &)> done) : Screen("CloudStream"), done_(std::move(done)) {
    name = "splash";
    set_background(theme::Color::hex(0x000000FF));
    auto &col = add<Column>(0);
    col.set_width(Dim::fill()).set_height(Dim::fill());
    col.set_justify(Align::Center);
    auto &anim = col.add<ImageView>(asset_url("brand/splash.webp"));
    anim.set_fit(ImageFit::Contain);
    anim.set_size(960, 548);
    anim.set_align(Align::Center, Align::Center);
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

}  // namespace csweb::ui
