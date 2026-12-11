// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/widgets/source_dropdown.hpp"

#include "ui/theme/home_tokens.hpp"
#include "ui/theme/theme.hpp"

#include <algorithm>
#include <cmath>

namespace csweb::ui {

using namespace wnk::ui;

namespace {
constexpr float kWinPadX = 28.0f;
constexpr float kWinPadY = 24.0f;
constexpr float kSourceRowH = 54.0f;
constexpr float kThinLineAlpha = 0.45f;
}  // namespace

// ---- HeaderIconButton: plain white icon (no bg), NAV SELECTED circle when active, label fades below on focus ----
class SourceDropdown::HeaderIconButton : public View {
 public:
    HeaderIconButton(std::string icon, std::string label, bool active, ClickHandler on_click)
        : label_(std::move(label)), active_(active), on_click_(std::move(on_click)) {
        set_focusable(true);
        set_focus_ring(false);
        accessible_label = label_;
        icon_ = &add<IconView>(icon_url(icon));
    }

    void set_active(bool on) { active_ = on; }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size) override { return {46.0f, 46.0f}; }

    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (e.action == wnk::input::Action::Confirm && e.phase == wnk::input::Phase::Press && on_click_) {
            on_click_(ui);
            return true;
        }
        return false;
    }

    void layout_content(Ui &ui, const wnk::Rect &c) override {
        const float sz = 24.0f * (1.0f + 0.06f * hover_t_);
        icon_->layout(ui, {c.cx() - sz * 0.5f, c.cy() - sz * 0.5f, sz, sz});
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        const float target = ui.is_focused(this) ? 1.0f : 0.0f;
        const float prev = hover_t_;
        hover_t_ += (target - hover_t_) * std::min(1.0f, dt / 0.15f);
        if (std::fabs(hover_t_ - prev) > 0.001f) layout_content(ui, frame());
    }

    void draw(Ui &ui) override {
        auto &r = ui.renderer();
        const wnk::Rect f = frame();
        if (active_) {
            r.fill_rect(f, ui.fade(theme::kSurfaceRaised), f.h * 0.5f);
        }
        if (hover_t_ > 0.02f) {
            const wnk::render::TextStyle sh{ui.theme().regular, 17.0f,
                                            ui.fade(theme::Color::hex(0x00000080).with_alpha(0.55f * hover_t_))};
            const wnk::render::TextStyle fg{ui.theme().regular, 17.0f, ui.fade(theme::kText.with_alpha(hover_t_))};
            const float tw = r.measure_text(fg, label_);
            const float tx = f.cx() - tw * 0.5f;
            const float ty = f.bottom() + 2.0f + r.ascent(fg);
            r.draw_text(sh, {tx, ty + 1.5f}, label_);
            r.draw_text(fg, {tx, ty}, label_);
        }
    }

 private:
    std::string label_;
    bool active_ = false;
    ClickHandler on_click_;
    IconView *icon_ = nullptr;
    float hover_t_ = 0.0f;
};

// ---- HeaderView: "Choose a source" + subtext on left, None & Random icons on right --------------------
class SourceDropdown::HeaderView : public View {
 public:
    HeaderView(HeaderIconButton &none_btn, HeaderIconButton &rand_btn)
        : none_btn_(none_btn), rand_btn_(rand_btn) {}

 protected:
    void layout_content(Ui &ui, const wnk::Rect &c) override {
        const float b = 46.0f;
        rand_btn_.layout(ui, {c.right() - b, c.y + 2.0f, b, b});
        none_btn_.layout(ui, {c.right() - b * 2.0f - 10.0f, c.y + 2.0f, b, b});
    }

    void draw(Ui &ui) override {
        auto &r = ui.renderer();
        const wnk::Rect f = frame();
        const wnk::render::TextStyle tsh{ui.theme().bold, theme::kHeadline, ui.fade(theme::Color::hex(0x00000059))};
        const wnk::render::TextStyle tfg{ui.theme().bold, theme::kHeadline, ui.fade(theme::kText)};
        const float ty = f.y + r.ascent(tfg);
        r.draw_text(tsh, {f.x, ty + 1.5f}, "Choose a source");
        r.draw_text(tfg, {f.x, ty}, "Choose a source");

        const wnk::render::TextStyle ssh{ui.theme().regular, theme::kMicro, ui.fade(theme::Color::hex(0x00000059))};
        const wnk::render::TextStyle sfg{ui.theme().regular, theme::kMicro,
                                         ui.fade(theme::kText.with_alpha(0.82f))};
        const float sy = f.y + r.line_height(tfg) + 4.0f + r.ascent(sfg);
        const char *sub = "The home page shows one source at a time.";
        r.draw_text(ssh, {f.x, sy + 1.5f}, sub);
        r.draw_text(sfg, {f.x, sy}, sub);
    }

 private:
    HeaderIconButton &none_btn_;
    HeaderIconButton &rand_btn_;
};

// ---- SectionHeader: small label + 1px thin white line below ----------------------------------------
class SourceDropdown::SectionHeader : public View {
 public:
    explicit SectionHeader(std::string text) : text_(std::move(text)) {}
    void set_text(std::string t) { text_ = std::move(t); }

 protected:
    void draw(Ui &ui) override {
        auto &r = ui.renderer();
        const wnk::Rect f = frame();
        const wnk::render::TextStyle sh{ui.theme().bold, theme::kMicro, ui.fade(theme::Color::hex(0x00000059))};
        const wnk::render::TextStyle fg{ui.theme().bold, theme::kMicro, ui.fade(theme::kText.with_alpha(0.86f))};
        const float y = f.y + r.ascent(fg);
        r.draw_text(sh, {f.x, y + 1.0f}, text_);
        r.draw_text(fg, {f.x, y}, text_);
        r.fill_rect({f.x, f.bottom() - 1.0f, f.w, 1.0f}, ui.fade(theme::kText.with_alpha(kThinLineAlpha)), 0.0f);
    }

 private:
    std::string text_;
};

// ---- StatusLine: quiet empty / loading text --------------------------------------------------------
class SourceDropdown::StatusLine : public View {
 public:
    void set_text(std::string t) { text_ = std::move(t); }

 protected:
    void draw(Ui &ui) override {
        if (text_.empty()) return;
        auto &r = ui.renderer();
        const wnk::Rect f = frame();
        const wnk::render::TextStyle fg{ui.theme().regular, theme::kCaption, ui.fade(theme::kText.with_alpha(0.75f))};
        r.draw_text(fg, {f.x + 12.0f, f.y + 14.0f + r.ascent(fg)}, text_);
    }

 private:
    std::string text_;
};

// ---- TypeRow: horizontal single-row multi-select type list with < / > overflow chevrons ------------
class SourceDropdown::TypeRow : public View {
 public:
    using ToggleHandler = std::function<void(Ui &, const settings::TypeChip &)>;

    explicit TypeRow(ToggleHandler on_toggle) : on_toggle_(std::move(on_toggle)) {
        set_focus_scope(false, true);
        chev_l_ = &add<IconView>(icon_url("chevron-left"));
        chev_r_ = &add<IconView>(icon_url("chevron-right"));
        chev_l_->set_visible(false);
        chev_r_->set_visible(false);
    }

    void set_chips(const std::vector<runtime::Provider> &providers, const std::set<std::string> &selected) {
        for (TypeItem *it : items_) remove_child(it);
        items_.clear();
        for (const auto &chip : settings::type_chips()) {
            if (!settings::chip_visible(chip, providers)) continue;
            const bool on = settings::chip_selected(chip, selected);
            auto &item = add<TypeItem>(chip.label, on, [this, chip](Ui &u) {
                if (on_toggle_) on_toggle_(u, chip);
            });
            item.name = "source.type." + chip.label;
            items_.push_back(&item);
        }
        scroll_x_ = scroll_target_ = 0.0f;
        invalidate();
    }

    void refresh_selected(const std::set<std::string> &selected) {
        size_t idx = 0;
        for (const auto &chip : settings::type_chips()) {
            if (idx >= items_.size()) break;
            if (items_[idx]->label() == chip.label) {
                items_[idx]->set_selected(settings::chip_selected(chip, selected));
                ++idx;
            }
        }
    }

    bool clips_children() const override { return true; }

 protected:
    void layout_content(Ui &ui, const wnk::Rect &c) override {
        const float chev_w = 22.0f;
        float x = c.x + (max_scroll_ > 1.0f ? chev_w + 4.0f : 0.0f);
        for (TypeItem *it : items_) {
            const wnk::Size sz = it->measure(ui, {9999.0f, c.h});
            it->layout(ui, {x - scroll_x_, c.y + (c.h - sz.h) * 0.5f, sz.w, sz.h});
            x += sz.w + 8.0f;
        }
        const float content_w = items_.empty() ? 0.0f : (x - 8.0f - (c.x + (max_scroll_ > 1.0f ? chev_w + 4.0f : 0.0f)));
        const float avail = std::max(0.0f, c.w - (content_w > c.w ? (chev_w + 4.0f) * 2.0f : 0.0f));
        max_scroll_ = std::max(0.0f, content_w - avail);
        scroll_target_ = std::clamp(scroll_target_, 0.0f, max_scroll_);
        scroll_x_ = std::clamp(scroll_x_, 0.0f, max_scroll_);
        chev_l_->layout(ui, {c.x, c.cy() - 10.0f, 20.0f, 20.0f});
        chev_r_->layout(ui, {c.right() - 20.0f, c.cy() - 10.0f, 20.0f, 20.0f});
    }

    void on_descendant_focused(Ui &ui, View *child, View *) override {
        const float chev_pad = max_scroll_ > 1.0f ? 26.0f : 0.0f;
        const wnk::Rect c = frame();
        float x = 0.0f;
        for (TypeItem *it : items_) {
            const float w = it->frame().w > 0.0f ? it->frame().w : it->measure(ui, {999.0f, c.h}).w;
            if (it == child) {
                const float view_w = std::max(1.0f, c.w - chev_pad * 2.0f);
                if (x < scroll_target_) scroll_target_ = x;
                else if (x + w > scroll_target_ + view_w) scroll_target_ = x + w - view_w;
                scroll_target_ = std::clamp(scroll_target_, 0.0f, max_scroll_);
                break;
            }
            x += w + 8.0f;
        }
    }

    bool on_wheel(Ui &, float notches) override {
        if (max_scroll_ <= 1.0f) return false;
        scroll_target_ = std::clamp(scroll_target_ - notches * 110.0f, 0.0f, max_scroll_);
        return true;
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        if (max_scroll_ > 1.0f && ui.pointer_active()) {
            const wnk::Rect sr = screen_rect();
            const wnk::Point pt = ui.pointer_position();
            int side = 0;
            if (pt.y >= sr.y && pt.y <= sr.y + sr.h && pt.x >= sr.x && pt.x <= sr.x + sr.w) {
                if (pt.x <= sr.x + 30.0f && scroll_target_ > 1.0f) side = -1;
                else if (pt.x >= sr.right() - 30.0f && scroll_target_ < max_scroll_ - 1.0f) side = 1;
            }
            if (side != edge_side_) {
                edge_side_ = side;
                edge_dwell_ = 0.0;
                edge_stepped_ = false;
            } else if (edge_side_ != 0) {
                edge_dwell_ += static_cast<double>(dt) * 1000.0;
                const double wait = edge_stepped_ ? 400.0 : 250.0;
                if (edge_dwell_ >= wait) {
                    edge_dwell_ = 0.0;
                    edge_stepped_ = true;
                    scroll_target_ = std::clamp(scroll_target_ + edge_side_ * 120.0f, 0.0f, max_scroll_);
                }
            }
        } else {
            edge_side_ = 0;
            edge_dwell_ = 0.0;
        }
        const float prev = scroll_x_;
        scroll_x_ += (scroll_target_ - scroll_x_) * std::min(1.0f, dt * 14.0f);
        if (std::fabs(scroll_x_ - prev) > 0.1f) layout_content(ui, frame());
        chev_l_->set_visible(max_scroll_ > 1.0f && scroll_x_ > 2.0f);
        chev_r_->set_visible(max_scroll_ > 1.0f && scroll_x_ < max_scroll_ - 2.0f);
    }

 private:
    class TypeItem : public View {
     public:
        TypeItem(std::string label, bool selected, ClickHandler on_click)
            : label_(std::move(label)), selected_(selected), on_click_(std::move(on_click)) {
            set_focusable(true);
            set_focus_ring(false);
            accessible_label = label_;
        }

        const std::string &label() const { return label_; }
        void set_selected(bool on) { selected_ = on; }

     protected:
        wnk::Size measure_content(Ui &ui, wnk::Size) override {
            const wnk::render::TextStyle ts{ui.theme().bold, theme::kCaption, theme::kText};
            return {ui.renderer().measure_text(ts, label_) + 28.0f, 40.0f};
        }

        bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
            if (e.action == wnk::input::Action::Confirm && e.phase == wnk::input::Phase::Press && on_click_) {
                on_click_(ui);
                return true;
            }
            return false;
        }

        void update(Ui &ui, float dt) override {
            View::update(ui, dt);
            const float target = ui.is_focused(this) ? 1.0f : 0.0f;
            hover_t_ += (target - hover_t_) * std::min(1.0f, dt / 0.18f);
        }

        void draw(Ui &ui) override {
            auto &r = ui.renderer();
            const wnk::Rect base = frame();
            const float scale = 1.0f + 0.03f * hover_t_;
            const float nw = base.w * scale;
            const float nh = base.h * scale;
            const wnk::Rect f{base.cx() - nw * 0.5f, base.cy() - nh * 0.5f, nw, nh};
            const theme::Color rest_bg = selected_ ? theme::kSurfaceRaised : theme::kSurfaceRaised.with_alpha(0.0f);
            const theme::Color foc_bg = theme::kFocusFill;
            const theme::Color bg{
                rest_bg.r + (foc_bg.r - rest_bg.r) * hover_t_,
                rest_bg.g + (foc_bg.g - rest_bg.g) * hover_t_,
                rest_bg.b + (foc_bg.b - rest_bg.b) * hover_t_,
                rest_bg.a + (foc_bg.a - rest_bg.a) * hover_t_,
            };
            if (bg.a > 0.005f) {
                r.fill_rect(f, ui.fade(bg), f.h * 0.5f);
            }
            const theme::Color rest_fg = theme::kText.with_alpha(selected_ ? 1.0f : 0.88f);
            const theme::Color foc_fg = theme::kOnFocus;
            const theme::Color fg_col{
                rest_fg.r + (foc_fg.r - rest_fg.r) * hover_t_,
                rest_fg.g + (foc_fg.g - rest_fg.g) * hover_t_,
                rest_fg.b + (foc_fg.b - rest_fg.b) * hover_t_,
                rest_fg.a + (foc_fg.a - rest_fg.a) * hover_t_,
            };
            const float sz = theme::kCaption * scale;
            const wnk::render::TextStyle fg{ui.theme().bold, sz, ui.fade(fg_col)};
            const float tw = r.measure_text(fg, label_);
            const float tx = f.cx() - tw * 0.5f;
            const float ty = f.y + (f.h - r.line_height(fg)) * 0.5f + r.ascent(fg);
            r.draw_text(fg, {tx, ty}, label_);
        }

     private:
        std::string label_;
        bool selected_ = false;
        ClickHandler on_click_;
        float hover_t_ = 0.0f;
    };

    ToggleHandler on_toggle_;
    std::vector<TypeItem *> items_;
    IconView *chev_l_ = nullptr;
    IconView *chev_r_ = nullptr;
    float scroll_x_ = 0.0f;
    float scroll_target_ = 0.0f;
    float max_scroll_ = 0.0f;
    int edge_side_ = 0;
    double edge_dwell_ = 0.0;
    bool edge_stepped_ = false;
};

// ---- SourceDropdown --------------------------------------------------------------------------------

SourceDropdown::SourceDropdown(View &anchor, HeightFn height_fn, PickSourceFn on_pick, ToggleTypesFn on_types)
    : MorphDropdown(anchor, home_tokens::kSourceWindowRadius),
      height_fn_(std::move(height_fn)),
      on_pick_(std::move(on_pick)),
      on_types_(std::move(on_types)) {
    none_btn_ = &body().add<HeaderIconButton>("none", "None", false, [this](Ui &u) {
        if (on_pick_) on_pick_(u, settings::kNoneProvider);
        close_morph(u);
    });
    none_btn_->name = "source.none";
    rand_btn_ = &body().add<HeaderIconButton>("refresh", "Random", false, [this](Ui &u) {
        if (on_pick_) on_pick_(u, settings::kRandomProvider);
        close_morph(u);
    });
    rand_btn_->name = "source.random";
    header_ = &body().add<HeaderView>(*none_btn_, *rand_btn_);
    type_hdr_ = &body().add<SectionHeader>("Type");
    type_row_ = &body().add<TypeRow>([this](Ui &u, const settings::TypeChip &chip) {
        types_ = settings::toggle_chip(chip, types_);
        type_row_->refresh_selected(types_);
        if (on_types_) on_types_(u, types_);
        rebuild_sources(true);
    });
    sources_hdr_ = &body().add<SectionHeader>("Sources");
    list_ = &body().add<ScrollList>(kSourceRowH, 0.0f, 6.0f);
    empty_line_ = &body().add<StatusLine>();
    empty_line_->set_visible(false);
    chev_up_ = &body().add<IconView>(icon_url("chevron-up"));
    chev_up_->set_visible(false);
    chev_down_ = &body().add<IconView>(icon_url("chevron-down"));
    chev_down_->set_visible(false);
}

void SourceDropdown::open(Ui &ui, std::vector<runtime::Provider> valid_providers, std::set<std::string> types,
                          std::string current_provider, bool loading_plugins) {
    valid_ = std::move(valid_providers);
    types_ = std::move(types);
    current_provider_ = std::move(current_provider);
    loading_plugins_ = loading_plugins;
    none_btn_->set_active(current_provider_.empty());
    type_row_->set_chips(valid_, types_);
    open_morph(ui);
    rebuild_sources(false, &ui);
    if (current_provider_.empty()) ui.focus(none_btn_);
}

void SourceDropdown::update_providers(std::vector<runtime::Provider> valid_providers, std::string current_provider,
                                      bool loading_plugins) {
    if (!is_open()) return;
    valid_ = std::move(valid_providers);
    current_provider_ = std::move(current_provider);
    loading_plugins_ = loading_plugins;
    none_btn_->set_active(current_provider_.empty());
    type_row_->set_chips(valid_, types_);
    rebuild_sources(false);
}

void SourceDropdown::rebuild_sources(bool reset_scroll, Ui *focus_ui) {
    list_->clear_children();
    const auto providers = settings::home_providers(valid_, types_);
    list_->set_items_count(providers.size());
    if (providers.empty()) {
        sources_hdr_->set_text("Sources · 0");
        empty_line_->set_text(loading_plugins_ && valid_.empty() ? "Loading sources..." : "No sources for these types");
        empty_line_->set_visible(true);
        list_->set_visible(false);
        return;
    }
    empty_line_->set_visible(false);
    list_->set_visible(true);
    sources_hdr_->set_text("Sources · " + std::to_string(providers.size()));
    View *sel_row = nullptr;
    for (size_t i = 0; i < providers.size(); ++i) {
        const auto &p = providers[i];
        const bool chosen = (p.name == current_provider_);
        auto &r = list_->add<OptionRow>(p.name, "", chosen, [this, name = p.name](Ui &u) {
            if (on_pick_) on_pick_(u, name);
            close_morph(u);
        });
        r.name = "provider." + p.name;
        if (chosen) {
            sel_row = &r;
            list_->request_initial_scroll(i);
        }
    }
    if (!sel_row && reset_scroll) list_->set_scroll_target(0.0f, true);
    if (focus_ui && sel_row && !current_provider_.empty()) focus_ui->focus(sel_row);
    invalidate();
}

wnk::Rect SourceDropdown::compute_target_rect() const {
    const wnk::Rect a = anchor().frame();
    const float right = a.right();
    const float left = std::max(400.0f, std::min(home_tokens::kSourceWindowLeftAnchor,
                                                 right - home_tokens::kSourceWindowMinWidth));
    const float w = std::max(home_tokens::kSourceWindowMinWidth, right - left);
    const float raw_h = height_fn_ ? height_fn_() : (1080.0f * home_tokens::kSourceWindowFallbackHeightRatio);
    const float h = std::clamp(raw_h, 420.0f, 1080.0f - a.y - 40.0f);
    return {right - w, a.y, w, h};
}

void SourceDropdown::layout_body(Ui &ui, const wnk::Rect &tgt) {
    const float x = tgt.x + kWinPadX;
    const float w = std::max(0.0f, tgt.w - kWinPadX * 2.0f);
    float y = tgt.y + kWinPadY;

    header_->layout(ui, {x, y, w, 72.0f});
    y += 78.0f;

    type_hdr_->layout(ui, {x, y, w, 30.0f});
    y += 34.0f;

    type_row_->layout(ui, {x, y, w, 42.0f});
    y += 52.0f;

    sources_hdr_->layout(ui, {x, y, w, 30.0f});
    y += 34.0f;

    const float list_h = std::max(60.0f, tgt.bottom() - kWinPadY - y);
    const wnk::Rect list_r{x, y, w, list_h};
    list_->layout(ui, list_r);
    empty_line_->layout(ui, list_r);

    const float csz = 20.0f;
    chev_up_->layout(ui, {list_r.cx() - csz * 0.5f, list_r.y + 2.0f, csz, csz});
    chev_down_->layout(ui, {list_r.cx() - csz * 0.5f, list_r.bottom() - 2.0f - csz, csz, csz});
}

void SourceDropdown::update_body(Ui &, float, float content_a) {
    const bool show_chev = content_a > 0.05f && list_->visible();
    chev_up_->set_visible(show_chev && list_->can_scroll_up());
    chev_down_->set_visible(show_chev && list_->can_scroll_down());
}

bool SourceDropdown::on_wheel(Ui &ui, float notches) {
    if (!is_open() || !list_->visible()) return false;
    return list_->handle_wheel(ui, notches);
}

}  // namespace csweb::ui
