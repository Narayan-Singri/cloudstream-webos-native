// SPDX-License-Identifier: GPL-3.0-or-later
//
// Launch splash: plain pure-black background playing the crisp 960x548 liquid-glass cloud animation.
#pragma once

#include "app/router.hpp"

#include "wnk/ui/navigation.hpp"

#include <functional>

namespace csweb::ui {

class SplashScreen : public wnk::ui::Screen {
 public:
    static constexpr float kSeconds = 2.0f;
    explicit SplashScreen(std::function<void(wnk::ui::Ui &)> done);
    bool on_back(wnk::ui::Ui &ui) override;

 protected:
    void update(wnk::ui::Ui &ui, float dt) override;

 private:
    std::function<void(wnk::ui::Ui &)> done_;
    float elapsed_ = 0;
};

}  // namespace csweb::ui
