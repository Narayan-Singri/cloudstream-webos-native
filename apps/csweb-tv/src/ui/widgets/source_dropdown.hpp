// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "runtime/runtime_types.hpp"
#include "settings/preferences.hpp"
#include "ui/widgets/morph_dropdown.hpp"

#include <functional>
#include <set>
#include <string>
#include <vector>

namespace csweb::ui {

/// Morphing source picker dropdown for HomeScreen's top-right Source pill.
/// Reuses MorphDropdown, MorphDropdown::ScrollList, and MorphDropdown::OptionRow.
class SourceDropdown : public MorphDropdown {
 public:
    using HeightFn = std::function<float()>;
    using PickSourceFn = std::function<void(wnk::ui::Ui &, const std::string &value)>;
    using ToggleTypesFn = std::function<void(wnk::ui::Ui &, const std::set<std::string> &types)>;

    SourceDropdown(wnk::ui::View &anchor, HeightFn height_fn, PickSourceFn on_pick, ToggleTypesFn on_types);

    void open(wnk::ui::Ui &ui, std::vector<runtime::Provider> valid_providers, std::set<std::string> types,
              std::string current_provider, bool loading_plugins);
    void update_providers(std::vector<runtime::Provider> valid_providers, std::string current_provider,
                          bool loading_plugins);

 protected:
    wnk::Rect compute_target_rect() const override;
    void layout_body(wnk::ui::Ui &ui, const wnk::Rect &panel_rect) override;
    void update_body(wnk::ui::Ui &ui, float dt, float content_alpha) override;
    bool on_wheel(wnk::ui::Ui &ui, float notches) override;

 private:
    class HeaderIconButton;
    class TypeRow;
    class HeaderView;
    class SectionHeader;
    class StatusLine;

    void rebuild_sources(bool reset_scroll, wnk::ui::Ui *focus_ui = nullptr);

    HeightFn height_fn_;
    PickSourceFn on_pick_;
    ToggleTypesFn on_types_;

    std::vector<runtime::Provider> valid_;
    std::set<std::string> types_;
    std::string current_provider_;
    bool loading_plugins_ = false;

    HeaderView *header_ = nullptr;
    HeaderIconButton *none_btn_ = nullptr;
    HeaderIconButton *rand_btn_ = nullptr;
    SectionHeader *type_hdr_ = nullptr;
    TypeRow *type_row_ = nullptr;
    SectionHeader *sources_hdr_ = nullptr;
    ScrollList *list_ = nullptr;
    StatusLine *empty_line_ = nullptr;
    IconView *chev_up_ = nullptr;
    IconView *chev_down_ = nullptr;
};

}  // namespace csweb::ui
