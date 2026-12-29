// SPDX-License-Identifier: GPL-3.0-or-later
//
// Settings (Apple TV two-column layout):
//   - Left: "Settings" heading at top-left + SettingsPreviewPanel (large icon + description)
//   - Right: scrollable column of grouped glass-outline pills + shared IosToggle
#pragma once

#include "settings/proxy_rules.hpp"

#include "app/router.hpp"

#include "wnk/async/async.hpp"
#include "wnk/ui/navigation.hpp"

namespace csweb::ui {

class SettingsPickerDropdown;
class SettingsPillRow;
class SettingsPreviewPanel;
class SettingsScrollList;
class TopBar;

class SettingsScreen : public wnk::ui::Screen {
 public:
    explicit SettingsScreen(app::Services &s);
    void on_show(wnk::ui::Ui &ui) override;
    void on_hide(wnk::ui::Ui &ui) override;

    wnk::ui::View *content_layer() const { return content_layer_; }
    TopBar *top_bar() const { return top_bar_; }

  protected:
    void layout_content(wnk::ui::Ui &ui, const wnk::Rect &content) override;
    bool on_wheel(wnk::ui::Ui &ui, float notches) override;

 private:
    void refresh();
    void choose_languages(wnk::ui::Ui &ui);
    void choose_media(wnk::ui::Ui &ui);
    // Settings → Network → Proxies: the providers and their rules; one provider's rule; its own proxy.
    void open_proxies(wnk::ui::Ui &ui, const std::string &focus = {});
    void open_proxy_rule(wnk::ui::Ui &ui, const std::string &provider);
    void open_personal_proxy(wnk::ui::Ui &ui, const std::string &provider, const settings::ProxyRule &cur);
    void open_tmdb_key_popup(wnk::ui::Ui &ui, bool from_toggle);
    void choose_tmdb_plugins(wnk::ui::Ui &ui);
    // About → Check for updates (issue #59): the latest release's manifest for this build.
    void check_for_updates(wnk::ui::Ui &ui);
    app::Services &s_;
    wnk::ui::View *content_layer_ = nullptr;
    wnk::ui::Label *title_ = nullptr;
    SettingsPreviewPanel *preview_ = nullptr;
    SettingsScrollList *list_ = nullptr;
    TopBar *top_bar_ = nullptr;
    SettingsPickerDropdown *picker_ = nullptr;
    wnk::ui::Label *runtime_ = nullptr, *home_ = nullptr;
    SettingsPillRow *langs_ = nullptr, *media_ = nullptr, *profiles_ = nullptr, *proxies_ = nullptr,
                    *tmdb_plugins_ = nullptr, *app_icon_ = nullptr, *update_ = nullptr;
    wnk::ui::View *tmdb_island_ = nullptr;
    wnk::ui::View *first_ = nullptr;
    bool shown_ = false;
    bool checking_ = false;
    wnk::async::CancellationSource update_cancel_;
    core::Signal::Subscription sub_;
    wnk::async::Lifetime life_;  // last: callbacks check it before touching the screen
};

}  // namespace csweb::ui
