// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/widgets/glass_dialog.hpp"
#include "ui/theme/player_tokens.hpp"

namespace csweb::ui {

GlassDialog::GlassDialog(std::string title, std::string message) : Dialog(std::move(title), std::move(message)) {}

void GlassDialog::set_panel_width(float width) {
    // The kit's Dialog adds its panel (a Column) first.
    if (!children().empty()) children().front()->set_width(wnk::ui::Dim::fixed(width));
}

GlowButton &GlassDialog::add_button(std::string text, wnk::ui::ClickHandler on_click) {
    if (!children().empty()) {
        auto *panel = children().front().get();
        if (!panel->children().empty()) {
            if (auto *row = dynamic_cast<wnk::ui::Row *>(panel->children().back().get())) {
                return row->add<GlowButton>(std::move(text), [this, on_click](wnk::ui::Ui &ui) {
                    dismiss(ui);
                    if (on_click) on_click(ui);
                });
            }
        }
    }
    return add<GlowButton>(std::move(text), std::move(on_click));
}

PillButton &GlassDialog::add_outline_button(std::string text, wnk::ui::ClickHandler on_click, bool strong) {
    auto make = [this, &text, &on_click, strong](wnk::ui::Row &row) -> PillButton & {
        auto &b = row.add<PillButton>(std::move(text), "", PillButton::Style::Glass,
                                     [this, on_click](wnk::ui::Ui &ui) {
                                         dismiss(ui);
                                         if (on_click) on_click(ui);
                                     },
                                     56);
        b.set_outline_style(true, strong);
        return b;
    };
    if (!children().empty()) {
        auto *panel = children().front().get();
        if (!panel->children().empty()) {
            if (auto *row = dynamic_cast<wnk::ui::Row *>(panel->children().back().get())) {
                return make(*row);
            }
        }
    }
    auto &b = add<PillButton>(std::move(text), "", PillButton::Style::Glass, std::move(on_click), 56);
    b.set_outline_style(true, strong);
    return b;
}

void GlassDialog::draw(wnk::ui::Ui &ui) {
    // As wnk::ui::Dialog::draw: the scrim and the panel fade in together. The kit's Dialog animates its
    // panel (its first child) by opacity and translation; the glass follows both.
    if (children().empty()) return;
    const wnk::ui::View &panel = *children().front();
    const float t = panel.opacity();
    const wnk::ui::Theme &th = ui.theme();
    const auto scrim = player_style_ ? player_tokens::kSharedScrim : th.scrim;
    const auto gstyle = player_style_ ? player_tokens::dialog_style() : glass::dialog_style();
    ui.renderer().fill_rect(frame(), ui.fade(scrim.with_alpha(scrim.a * t)));
    surface_.draw(ui, panel.frame(), 24, gstyle, t, panel.translation());
}

}  // namespace csweb::ui
