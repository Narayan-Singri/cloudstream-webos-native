// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/settings_screen.hpp"

#include "core/app_update.hpp"
#include "core/guard.hpp"
#include "runtime/network_settings.hpp"
#include "net/proxy_pool.hpp"
#include "net/tmdb_service.hpp"
#include "settings/preferences.hpp"
#include "settings/proxy_rules.hpp"
#include "ui/dialogs/clear_watch_history.hpp"
#include "ui/dialogs/multi_select.hpp"
#include "ui/theme/player_tokens.hpp"
#include "ui/theme/theme.hpp"
#include "ui/widgets/glass_dialog.hpp"
#include "ui/widgets/glow_controls.hpp"
#include "ui/widgets/icons.hpp"
#include "ui/widgets/ios_toggle.hpp"
#include "ui/widgets/morph_dropdown.hpp"
#include "ui/widgets/top_bar.hpp"

#include "wnk/log.hpp"
#include "wnk/ui/forms.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <iterator>
#include <set>

#ifndef CSWEB_VERSION
#define CSWEB_VERSION "dev"
#endif

namespace csweb::ui {

using namespace wnk::ui;

namespace {
constexpr float kRightColW = 826.0f;   // ~43% of 1920px canvas (reverted from 50%)
constexpr float kPillH = 58.0f;        // original pill height at 1080p
constexpr float kPillFont = theme::kLabel;  // 26px original font
constexpr float kChevSize = 16.0f;
constexpr float kRowGap = 10.0f;
constexpr float kHeaderH = 40.0f;
constexpr float kPillPadX = 26.0f;
constexpr float kListBottomPad = 64.0f;  // >= 64px bottom padding so trailing info text is never cut off

std::string upper_ascii(std::string s) {
    for (char &c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

theme::Color lerp_color(const theme::Color &a, const theme::Color &b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}

void draw_glass_pill_bg(Ui &ui, const wnk::Rect &base, float focus_t) {
    const float s = 1.0f + 0.02f * focus_t;
    const float nw = base.w * s, nh = base.h * s;
    const wnk::Rect f{base.cx() - nw * 0.5f, base.cy() - nh * 0.5f, nw, nh};
    const float rad = f.h * 0.5f;
    auto &r = ui.renderer();
    if (focus_t < 0.99f) {
        // Subtle glass border glow + 1px border (no inner backdrop-filter)
        const float ga = 0.09f * (1.0f - focus_t);
        r.stroke_rect({f.x - 1.5f, f.y - 1.5f, f.w + 3.0f, f.h + 3.0f},
                      ui.fade(theme::Color::hex(0xFFFFFFFF).with_alpha(ga)), 2.5f, rad + 1.5f);
    }
    const theme::Color rest_fill = theme::Color::hex(0xFFFFFF0A);  // rgba(255,255,255,0.04)
    r.fill_rect(f, ui.fade(lerp_color(rest_fill, theme::kFocusFill, focus_t)), rad);
    if (focus_t < 0.99f) {
        r.stroke_rect(f, ui.fade(theme::Color::hex(0xFFFFFF47).with_alpha(0.28f * (1.0f - focus_t))), 1.0f, rad);
        r.stroke_rect({f.x + 0.5f, f.y + 0.5f, f.w - 1.0f, f.h - 1.0f},
                      ui.fade(theme::Color::hex(0xFFFFFF1F).with_alpha(0.12f * (1.0f - focus_t))), 0.5f, rad - 0.5f);
    }
}

std::string join(const std::vector<std::string> &v, size_t max) {
    std::string out;
    for (size_t i = 0; i < v.size() && i < max; i++) out += (out.empty() ? "" : ", ") + v[i];
    if (v.size() > max) out += " +" + std::to_string(v.size() - max);
    return out;
}

std::vector<std::string> seek_options() { return {"5 s", "10 s", "15 s", "20 s", "30 s", "45 s", "60 s"}; }
constexpr int kSeekValues[] = {5, 10, 15, 20, 30, 45, 60};
int seek_index(long long seconds) {
    for (int i = 0; i < 7; i++) {
        if (kSeekValues[i] == seconds) return i;
    }
    return 1;
}
constexpr int kSubtitleSizes[] = {75, 100, 125, 150, 175, 200};

// Proxy countries: every country ProxyScrape's free list had proxies for on 2026-11-23 (its
// proxies/countries/<code>/ files), by name. A country that has none at the moment reports that.
struct ProxyCountry {
    const char *name, *code;
};
constexpr ProxyCountry kProxyCountries[] = {
    {"Albania", "al"}, {"Argentina", "ar"}, {"Australia", "au"}, {"Austria", "at"}, {"Bangladesh", "bd"},
    {"Belgium", "be"}, {"Benin", "bj"}, {"Bolivia", "bo"}, {"Brazil", "br"}, {"Bulgaria", "bg"}, {"Cambodia", "kh"},
    {"Cameroon", "cm"}, {"Canada", "ca"}, {"Chile", "cl"}, {"China", "cn"}, {"Colombia", "co"}, {"Cyprus", "cy"},
    {"Czechia", "cz"}, {"Denmark", "dk"}, {"Dominican Republic", "do"}, {"Ecuador", "ec"}, {"Egypt", "eg"},
    {"Finland", "fi"}, {"France", "fr"}, {"Georgia", "ge"}, {"Germany", "de"}, {"Greece", "gr"}, {"Guatemala", "gt"},
    {"Honduras", "hn"}, {"Hong Kong", "hk"}, {"Hungary", "hu"}, {"India", "in"}, {"Indonesia", "id"}, {"Iran", "ir"},
    {"Iraq", "iq"}, {"Italy", "it"}, {"Japan", "jp"}, {"Kazakhstan", "kz"}, {"Kenya", "ke"}, {"Kyrgyzstan", "kg"},
    {"Latvia", "lv"}, {"Lebanon", "lb"}, {"Libya", "ly"}, {"Lithuania", "lt"}, {"Malawi", "mw"}, {"Malaysia", "my"},
    {"Mexico", "mx"}, {"Mongolia", "mn"}, {"Nepal", "np"}, {"Nigeria", "ng"}, {"Pakistan", "pk"},
    {"Palestine", "ps"}, {"Panama", "pa"}, {"Paraguay", "py"}, {"Peru", "pe"}, {"Philippines", "ph"},
    {"Poland", "pl"}, {"Puerto Rico", "pr"}, {"Qatar", "qa"}, {"Romania", "ro"}, {"Russia", "ru"},
    {"Saudi Arabia", "sa"}, {"Serbia", "rs"}, {"Seychelles", "sc"}, {"Singapore", "sg"}, {"South Africa", "za"},
    {"South Korea", "kr"}, {"Spain", "es"}, {"Sweden", "se"}, {"Switzerland", "ch"}, {"Syria", "sy"},
    {"Taiwan", "tw"}, {"Thailand", "th"}, {"The Netherlands", "nl"}, {"Turkey", "tr"}, {"Ukraine", "ua"},
    {"United Arab Emirates", "ae"}, {"United Kingdom", "gb"}, {"United States", "us"}, {"Uruguay", "uy"},
    {"Uzbekistan", "uz"}, {"Venezuela", "ve"}, {"Vietnam", "vn"},
};
const char *country_name(const std::string &code) {
    for (const auto &c : kProxyCountries) {
        if (code == c.code) return c.name;
    }
    return "?";
}

std::string rule_label(const settings::ProxyRule &r) {
    switch (r.type) {
        case settings::ProxyRule::Type::Free: return std::string("Free proxy · ") + country_name(r.country);
        case settings::ProxyRule::Type::Personal: return "My proxy · " + net::proxy_label(r.url);
        case settings::ProxyRule::Type::Off: break;
    }
    return "Direct";
}

// user:password for a proxy URL, each part percent-encoded (':' and '@' are separators there).
std::string url_login(const std::string &user, const std::string &password) {
    auto enc = [](const std::string &v) {
        static const char *hex = "0123456789ABCDEF";
        std::string out;
        for (unsigned char c : v) {
            if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
                out += static_cast<char>(c);
            } else {
                out += '%';
                out += hex[c >> 4];
                out += hex[c & 15];
            }
        }
        return out;
    };
    if (user.empty() && password.empty()) return {};
    return enc(user) + (password.empty() ? "" : ":" + enc(password));
}

using PreviewFn = std::function<void(const std::string &icon, const std::string &desc)>;
class TmdbInlineIconBtn : public View {
 public:
    TmdbInlineIconBtn(std::string icon, std::string label, ClickHandler on_click)
        : on_click_(std::move(on_click)) {
        set_focusable(true);
        set_focus_ring(false);
        accessible_label = std::move(label);
        icon_ = &add<IconView>(icon_url(icon));
    }

    void set_icon(const std::string &icon) { icon_->set_url(icon_url(icon)); }
    void set_icon_color(theme::Color c) { icon_->set_tint(c); }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size) override { return {28.0f, 28.0f}; }

    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (e.action == wnk::input::Action::Confirm && e.phase == wnk::input::Phase::Press) {
            if (on_click_) on_click_(ui);
            return true;
        }
        return false;
    }

    void layout_content(Ui &ui, const wnk::Rect &c) override {
        icon_->layout(ui, {c.x + 3.0f, c.y + 3.0f, c.w - 6.0f, c.h - 6.0f});
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        focus_t_ += ((ui.is_focused(this) ? 1.0f : 0.0f) - focus_t_) * std::min(1.0f, dt / 0.14f);
    }

    void draw(Ui &ui) override {
        if (focus_t_ > 0.02f) {
            const wnk::Rect f = frame();
            ui.renderer().stroke_rect(f, ui.fade(theme::Color::hex(0xFFFFFFFF).with_alpha(0.85f * focus_t_)), 1.5f,
                                      f.h * 0.5f);
        }
        View::draw(ui);
    }

 private:
    ClickHandler on_click_;
    IconView *icon_ = nullptr;
    float focus_t_ = 0.0f;
};

class SettingsTmdbIslandRow : public View {
 public:
    SettingsTmdbIslandRow(bool initial_on, std::string key, std::function<void(Ui &, bool)> on_toggle,
                          std::function<void(Ui &)> on_edit, PreviewFn on_preview)
        : on_(initial_on), key_(std::move(key)), on_toggle_(std::move(on_toggle)), on_edit_(std::move(on_edit)),
          on_preview_(std::move(on_preview)) {
        set_focusable(true);
        set_focus_ring(false);
        set_width(Dim::fill());
        accessible_label = "Load posters using the TMDB API";
        toggle_ = &add<IosToggle>(initial_on, [this](Ui &u, bool on) {
            on_ = on;
            if (on_toggle_) on_toggle_(u, on);
        });
        toggle_->set_focusable(false);
        toggle_->set_show_focus_ring(false);

        eye_ = &add<TmdbInlineIconBtn>("eye", "Show", [this](Ui &) {
            unmasked_ = !unmasked_;
            eye_->set_icon(unmasked_ ? "eye-off" : "eye");
            eye_->accessible_label = unmasked_ ? "Hide" : "Show";
            invalidate();
        });

        edit_ = &add<TmdbInlineIconBtn>("pencil", "Edit", [this](Ui &u) {
            if (on_edit_) on_edit_(u);
        });
    }

    void set_state(bool on, const std::string &key) {
        on_ = on;
        key_ = key;
        toggle_->set_value(on);
        const bool show_sub = on_ && !key_.empty();
        eye_->set_visible(show_sub);
        edit_->set_visible(show_sub);
        invalidate();
    }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size available) override {
        const bool show_sub = on_ && !key_.empty();
        return {available.w > 0.0f ? available.w : kRightColW, show_sub ? 94.0f : kPillH};
    }

    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (e.phase == wnk::input::Phase::Release) return false;
        if (e.action == wnk::input::Action::Confirm && ui.is_focused(this)) {
            toggle_->toggle(ui);
            return true;
        }
        if (on_ && !key_.empty()) {
            if (e.action == wnk::input::Action::Right) {
                if (ui.is_focused(this)) { ui.focus(eye_); return true; }
                if (ui.is_focused(eye_)) { ui.focus(edit_); return true; }
            } else if (e.action == wnk::input::Action::Left) {
                if (ui.is_focused(edit_)) { ui.focus(eye_); return true; }
                if (ui.is_focused(eye_)) { ui.focus(this); return true; }
            }
        }
        return false;
    }

    void on_focus_changed(Ui &ui, bool focused) override {
        View::on_focus_changed(ui, focused);
        if (focused && on_preview_) {
            on_preview_("preview-poster",
                        "Loads high-quality posters with formatted titles, plus cast and other info from TMDB, on the "
                        "Home hero and the details page.\n* You need to add your own TMDB API key to use this.");
        }
    }

    void layout_content(Ui &ui, const wnk::Rect &c) override {
        const wnk::Size ts = toggle_->measure(ui, {c.w, kPillH});
        toggle_->layout(ui, {c.right() - kPillPadX - ts.w + 4.0f, c.y + (kPillH - ts.h) * 0.5f, ts.w, ts.h});
        const bool show_sub = on_ && !key_.empty();
        eye_->set_visible(show_sub);
        edit_->set_visible(show_sub);
        if (show_sub) {
            const float tx = c.x + kPillPadX;
            const wnk::render::TextStyle ks{ui.theme().regular, 19.0f, theme::kTextSecondary};
            const std::string disp = "API key: " + (unmasked_ ? key_ : net::TmdbService::mask_key(key_));
            const float max_kw = std::max(80.0f, c.w - kPillPadX * 2.0f - 80.0f);
            const float kw = std::min(ui.renderer().measure_text(ks, disp), max_kw);
            const float by = c.y + kPillH - 4.0f;
            eye_->layout(ui, {tx + kw + 12.0f, by, 28.0f, 28.0f});
            edit_->layout(ui, {tx + kw + 12.0f + 28.0f + 8.0f, by, 28.0f, 28.0f});
        }
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        focus_t_ += ((ui.is_focused(this) ? 1.0f : 0.0f) - focus_t_) * std::min(1.0f, dt / 0.16f);
    }

    void draw(Ui &ui) override {
        const wnk::Rect base = frame();
        draw_glass_pill_bg(ui, base, focus_t_);
        auto &r = ui.renderer();
        const theme::Color fg = lerp_color(theme::kText, theme::kOnFocus, focus_t_);
        const wnk::render::TextStyle ts{ui.theme().bold, theme::kLabel, ui.fade(fg)};
        const float tx = base.x + kPillPadX;
        const float room = std::max(0.0f, base.right() - kPillPadX - 92.0f - tx);
        std::string shown = "Load posters using the TMDB API";
        if (r.measure_text(ts, shown) > room) {
            const auto lines = Label::wrap(r, ts, shown, room, 1);
            shown = lines.empty() ? std::string() : lines.front();
        }
        const float ty = base.y + (kPillH - r.line_height(ts)) * 0.5f + r.ascent(ts);
        r.draw_text(ts, {tx, ty}, shown);

        if (on_ && !key_.empty()) {
            std::string disp = "API key: " + (unmasked_ ? key_ : net::TmdbService::mask_key(key_));
            const theme::Color kcol = lerp_color(theme::kTextSecondary, theme::kOnFocus, focus_t_);
            const wnk::render::TextStyle ks{ui.theme().regular, 19.0f, ui.fade(kcol)};
            const float max_kw = std::max(80.0f, base.w - kPillPadX * 2.0f - 80.0f);
            if (r.measure_text(ks, disp) > max_kw) {
                const auto lines = Label::wrap(r, ks, disp, max_kw, 1);
                disp = lines.empty() ? std::string() : lines.front();
            }
            const float kw = std::min(r.measure_text(ks, disp), max_kw);
            const float ky = base.y + kPillH - 1.0f + r.ascent(ks);
            r.draw_text(ks, {tx, ky}, disp);
            r.fill_rect({tx, ky + 2.0f, kw, 1.0f}, ui.fade(kcol.with_alpha(0.55f)));
            const float by = base.y + kPillH - 4.0f;
            eye_->layout(ui, {tx + kw + 12.0f, by, 28.0f, 28.0f});
            edit_->layout(ui, {tx + kw + 12.0f + 28.0f + 8.0f, by, 28.0f, 28.0f});
            eye_->set_icon_color(kcol);
            edit_->set_icon_color(kcol);
        }
        View::draw(ui);
    }

 private:
    bool on_ = false;
    bool unmasked_ = false;
    std::string key_;
    std::function<void(Ui &, bool)> on_toggle_;
    std::function<void(Ui &)> on_edit_;
    PreviewFn on_preview_;
    IosToggle *toggle_ = nullptr;
    TmdbInlineIconBtn *eye_ = nullptr, *edit_ = nullptr;
    float focus_t_ = 0.0f;
};

class ProxyPillTextField : public GlowTextField {
 public:
    explicit ProxyPillTextField(std::string placeholder) : GlowTextField(std::move(placeholder)) {
        set_chromeless(true);
        set_width(Dim::fill());
        set_height(Dim::fixed(60.0f));
        set_padding({28.0f, 12.0f, 28.0f, 12.0f});
    }

 protected:
    void update(Ui &ui, float dt) override {
        GlowTextField::update(ui, dt);
        const float target = ui.is_focused(this) ? 1.0f : 0.0f;
        focus_t_ += (target - focus_t_) * std::min(1.0f, dt / 0.22f);
    }

    void draw(Ui &ui) override {
        const wnk::Rect base = frame();
        const float s = 1.0f + 0.015f * focus_t_;
        const float nw = base.w * s, nh = base.h * (1.0f + 0.10f * focus_t_);
        const wnk::Rect f{base.x + (base.w - nw) * 0.5f, base.y + (base.h - nh) * 0.5f - 2.0f * focus_t_, nw, nh};
        const float rad = f.h * 0.5f;
        auto &r = ui.renderer();
        r.fill_rect(f, ui.fade(theme::kGlass), rad);
        surface_.draw(ui, f, rad, glass::panel_style(), ui.alpha(), {}, glass::scroll_shift(*this));
        r.stroke_rect(f, ui.fade(ui.is_focused(this) ? theme::Color::hex(0xFFFFFFFF) : theme::Color::hex(0xFFFFFF55)),
                      ui.is_focused(this) ? 2.5f : 1.5f, rad);
        GlowTextField::draw(ui);
    }

 private:
    float focus_t_ = 0.0f;
    glass::Surface surface_;
};

}  // namespace

// ====================================================================================================
// SettingsPreviewPanel: left-side large icon (~280px) + centered description, 160ms opacity cross-fade
// ====================================================================================================
class SettingsPreviewPanel : public View {
 public:
    SettingsPreviewPanel() = default;

    void set_preview(const std::string &icon_name, const std::string &desc) {
        const std::string target_icon = icon_name.empty() ? "preview-gear" : icon_name;
        if (target_icon == cur_icon_name_ && desc == cur_desc_) return;
        if (!cur_icon_name_.empty()) {
            prev_icon_name_ = cur_icon_name_;
            prev_desc_ = cur_desc_;
            if (prev_icon_) remove_child(prev_icon_);
            prev_icon_ = cur_icon_;
            cur_icon_ = nullptr;
            fade_t_ = 0.0f;
        } else {
            fade_t_ = 1.0f;
        }
        cur_icon_name_ = target_icon;
        cur_desc_ = desc;
        cur_icon_ = &add<IconView>(icon_url(cur_icon_name_));
        cur_icon_->set_opacity(fade_t_ * 0.85f);
        invalidate();
    }

    bool handle_wheel(Ui &ui, float notches) { return on_wheel(ui, notches); }

 protected:
    void layout_content(Ui &ui, const wnk::Rect &c) override {
        const float sz = icon_size(c);
        const float desc_h = measure_desc_height(ui, c, cur_desc_);
        const float block_h = sz + (desc_h > 0.0f ? 36.0f + desc_h : 0.0f);
        const float iy = c.y + std::max(0.0f, (c.h - block_h) * 0.5f);
        const wnk::Rect ir{c.cx() - sz * 0.5f, iy, sz, sz};
        if (prev_icon_) prev_icon_->layout(ui, ir);
        if (cur_icon_) cur_icon_->layout(ui, ir);
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        if (fade_t_ < 1.0f) {
            fade_t_ = std::min(1.0f, fade_t_ + dt / 0.16f);
            if (cur_icon_) cur_icon_->set_opacity(fade_t_ * 0.85f);
            if (prev_icon_) prev_icon_->set_opacity((1.0f - fade_t_) * 0.85f);
            if (fade_t_ >= 1.0f && prev_icon_) {
                remove_child(prev_icon_);
                prev_icon_ = nullptr;
                prev_desc_.clear();
            }
        }
    }

    void draw(Ui &ui) override {
        auto &r = ui.renderer();
        const wnk::Rect c = frame();
        const float sz = icon_size(c);
        const float font_sz = 1920.0f * 0.014f;  // ~27px at 1920 wide
        auto draw_desc = [&](const std::string &txt, float alpha) {
            if (txt.empty() || alpha <= 0.01f) return;
            const wnk::render::TextStyle ts{ui.theme().regular, font_sz,
                                            ui.fade(theme::kTextSecondary.with_alpha(0.85f * alpha))};
            const float max_w = c.w * 0.80f;
            const auto lines = Label::wrap(r, ts, txt, max_w, 3);
            const float lh = font_sz * 1.35f;
            const float desc_h = static_cast<float>(lines.size()) * lh;
            const float block_h = sz + 36.0f + desc_h;
            const float iy = c.y + std::max(0.0f, (c.h - block_h) * 0.5f);
            float y = iy + sz + 36.0f + r.ascent(ts);
            for (const auto &line : lines) {
                const float lw = r.measure_text(ts, line);
                r.draw_text(ts, {c.cx() - lw * 0.5f, y}, line);
                y += lh;
            }
        };
        if (prev_icon_ && fade_t_ < 1.0f) draw_desc(prev_desc_, 1.0f - fade_t_);
        draw_desc(cur_desc_, fade_t_);
    }

 private:
    static float icon_size(const wnk::Rect &c) {
        const float max_fit = std::min(c.w - 40.0f, c.h - 150.0f);
        return std::min(1920.0f * 0.24f, std::max(180.0f, max_fit));
    }

    static float measure_desc_height(Ui &ui, const wnk::Rect &c, const std::string &txt) {
        if (txt.empty()) return 0.0f;
        const float font_sz = 1920.0f * 0.014f;
        const wnk::render::TextStyle ts{ui.theme().regular, font_sz, theme::kTextSecondary};
        const auto lines = Label::wrap(ui.renderer(), ts, txt, c.w * 0.80f, 3);
        return static_cast<float>(lines.size()) * (font_sz * 1.35f);
    }
    std::string cur_icon_name_, prev_icon_name_;
    std::string cur_desc_, prev_desc_;
    IconView *cur_icon_ = nullptr;
    IconView *prev_icon_ = nullptr;
    float fade_t_ = 1.0f;
};

// ====================================================================================================
// SettingsGroupHeader: non-focusable uppercase, letter-spaced section label
// ====================================================================================================
class SettingsGroupHeader : public View {
 public:
    explicit SettingsGroupHeader(std::string title) : title_(upper_ascii(std::move(title))) {
        set_focusable(false);
        set_width(Dim::fill());
    }

    bool handle_wheel(Ui &ui, float notches) { return on_wheel(ui, notches); }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size available) override {
        return {available.w > 0.0f ? available.w : kRightColW, kHeaderH};
    }

    void draw(Ui &ui) override {
        auto &r = ui.renderer();
        const wnk::Rect f = frame();
        const wnk::render::TextStyle ts{ui.theme().bold, 18.0f, ui.fade(theme::kTextSecondary)};
        float x = f.x + kPillPadX;
        const float y = f.bottom() - 8.0f;
        char buf[2] = {0, 0};
        for (char ch : title_) {
            buf[0] = ch;
            x += r.draw_text(ts, {x, y}, buf) + 2.2f;
        }
    }

 private:
    std::string title_;
};

// ====================================================================================================
// SettingsPillRow: glass-outline pill with optional right value + ">" chevron
// ====================================================================================================
class SettingsPillRow : public View {
 public:
    SettingsPillRow(std::string title, std::string value, std::string preview_icon, std::string preview_desc,
                    ClickHandler on_click, PreviewFn on_preview)
        : title_(std::move(title)),
          value_(std::move(value)),
          preview_icon_(std::move(preview_icon)),
          preview_desc_(std::move(preview_desc)),
          on_click_(std::move(on_click)),
          on_preview_(std::move(on_preview)) {
        set_focusable(true);
        set_focus_ring(false);
        set_width(Dim::fill());
        accessible_label = title_;
        chev_light_ = &add<IconView>(icon_url("chevron-right"));
        chev_light_->set_opacity(0.75f);
        chev_dark_ = &add<IconView>(icon_url("chevron-right", true));
        chev_dark_->set_visible(false);
    }

    void set_value(std::string v) {
        if (value_ == v) return;
        value_ = std::move(v);
        invalidate();
    }

    void set_keep_focused_look(bool on) { keep_focused_look_ = on; }

    const std::string &preview_icon() const { return preview_icon_; }
    const std::string &preview_desc() const { return preview_desc_; }

    bool handle_wheel(Ui &ui, float notches) { return on_wheel(ui, notches); }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size available) override {
        return {available.w > 0.0f ? available.w : kRightColW, kPillH};
    }

    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (e.action == wnk::input::Action::Confirm && e.phase == wnk::input::Phase::Press && on_click_) {
            on_click_(ui);
            return true;
        }
        return false;
    }

    void on_focus_changed(Ui &ui, bool focused) override {
        View::on_focus_changed(ui, focused);
        if (focused && on_preview_) on_preview_(preview_icon_, preview_desc_);
    }

    void layout_content(Ui &ui, const wnk::Rect &c) override {
        const float s = 1.0f + 0.02f * focus_t_;
        const float nw = c.w * s;
        const float cx = c.cx() + nw * 0.5f - kPillPadX * s - kChevSize;
        const wnk::Rect cr{cx, c.cy() - kChevSize * 0.5f, kChevSize, kChevSize};
        chev_light_->layout(ui, cr);
        chev_dark_->layout(ui, cr);
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        const float prev = focus_t_;
        const bool active = ui.is_focused(this) || keep_focused_look_;
        focus_t_ += ((active ? 1.0f : 0.0f) - focus_t_) * std::min(1.0f, dt / 0.16f);
        const bool dark = focus_t_ >= 0.45f;
        if (dark != dark_shown_) {
            dark_shown_ = dark;
            chev_light_->set_visible(!dark);
            chev_dark_->set_visible(dark);
        }
        if (std::fabs(focus_t_ - prev) > 0.001f) layout_content(ui, frame());
    }

    void draw(Ui &ui) override {
        const wnk::Rect base = frame();
        draw_glass_pill_bg(ui, base, focus_t_);
        auto &r = ui.renderer();
        const float s = 1.0f + 0.02f * focus_t_;
        const float nw = base.w * s, nh = base.h * s;
        const wnk::Rect f{base.cx() - nw * 0.5f, base.cy() - nh * 0.5f, nw, nh};
        const theme::Color fg = lerp_color(theme::kText, theme::kOnFocus, focus_t_);
        const theme::Color val_col = lerp_color(theme::kTextSecondary, theme::Color::hex(0x3A3D45FF), focus_t_);

        const wnk::render::TextStyle ts{ui.theme().bold, kPillFont * s, ui.fade(fg)};
        const wnk::render::TextStyle vs{ui.theme().regular, kPillFont * s, ui.fade(val_col)};

        const float right_edge = f.right() - kPillPadX * s - 26.0f;
        float val_w = 0.0f;
        std::string val_shown = value_;
        if (!val_shown.empty()) {
            const float max_val = f.w * 0.42f;
            if (r.measure_text(vs, val_shown) > max_val) {
                const auto lines = Label::wrap(r, vs, val_shown, max_val, 1);
                val_shown = lines.empty() ? std::string() : lines.front();
            }
            val_w = r.measure_text(vs, val_shown);
            const float vy = f.y + (f.h - r.line_height(vs)) * 0.5f + r.ascent(vs);
            r.draw_text(vs, {right_edge - val_w, vy}, val_shown);
        }

        const float tx = f.x + kPillPadX * s;
        const float room = std::max(0.0f, right_edge - val_w - (val_w > 0 ? 16.0f : 0.0f) - tx);
        std::string t_shown = title_;
        if (r.measure_text(ts, t_shown) > room) {
            const auto lines = Label::wrap(r, ts, t_shown, room, 1);
            t_shown = lines.empty() ? std::string() : lines.front();
        }
        const float ty = f.y + (f.h - r.line_height(ts)) * 0.5f + r.ascent(ts);
        r.draw_text(ts, {tx, ty}, t_shown);
    }

 private:
    std::string title_, value_, preview_icon_, preview_desc_;
    ClickHandler on_click_;
    PreviewFn on_preview_;
    IconView *chev_light_ = nullptr;
    IconView *chev_dark_ = nullptr;
    bool dark_shown_ = false;
    bool keep_focused_look_ = false;
    float focus_t_ = 0.0f;
};

// ====================================================================================================
// SettingsToggleRow: glass-outline pill embedding the shared IosToggle on the right (no ">" chevron)
// ====================================================================================================
class SettingsToggleRow : public View {
 public:
    SettingsToggleRow(std::string title, bool initial, std::string preview_icon, std::string preview_desc,
                      std::function<void(Ui &, bool)> on_change, PreviewFn on_preview)
        : title_(std::move(title)),
          preview_icon_(std::move(preview_icon)),
          preview_desc_(std::move(preview_desc)),
          on_preview_(std::move(on_preview)) {
        set_focusable(true);
        set_focus_ring(false);
        set_width(Dim::fill());
        accessible_label = title_;
        toggle_ = &add<IosToggle>(initial, std::move(on_change));
        toggle_->set_focusable(false);
        toggle_->set_show_focus_ring(false);
    }

    bool handle_wheel(Ui &ui, float notches) { return on_wheel(ui, notches); }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size available) override {
        return {available.w > 0.0f ? available.w : kRightColW, kPillH};
    }

    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (e.action == wnk::input::Action::Confirm && e.phase == wnk::input::Phase::Press) {
            toggle_->toggle(ui);
            return true;
        }
        return false;
    }

    void on_focus_changed(Ui &ui, bool focused) override {
        View::on_focus_changed(ui, focused);
        if (focused && on_preview_) on_preview_(preview_icon_, preview_desc_);
    }

    void layout_content(Ui &ui, const wnk::Rect &c) override {
        const wnk::Size ts = toggle_->measure(ui, {c.w, c.h});
        toggle_->layout(ui, {c.right() - kPillPadX - ts.w + 4.0f, c.cy() - ts.h * 0.5f, ts.w, ts.h});
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        focus_t_ += ((ui.is_focused(this) ? 1.0f : 0.0f) - focus_t_) * std::min(1.0f, dt / 0.16f);
    }

    void draw(Ui &ui) override {
        const wnk::Rect base = frame();
        draw_glass_pill_bg(ui, base, focus_t_);
        auto &r = ui.renderer();
        const float s = 1.0f + 0.02f * focus_t_;
        const float nw = base.w * s, nh = base.h * s;
        const wnk::Rect f{base.cx() - nw * 0.5f, base.cy() - nh * 0.5f, nw, nh};
        const theme::Color fg = lerp_color(theme::kText, theme::kOnFocus, focus_t_);
        const wnk::render::TextStyle ts{ui.theme().bold, theme::kLabel * s, ui.fade(fg)};
        const float tx = f.x + kPillPadX * s;
        const float room = std::max(0.0f, f.right() - kPillPadX * s - 92.0f - tx);
        std::string shown = title_;
        if (r.measure_text(ts, shown) > room) {
            const auto lines = Label::wrap(r, ts, shown, room, 1);
            shown = lines.empty() ? std::string() : lines.front();
        }
        const float ty = f.y + (f.h - r.line_height(ts)) * 0.5f + r.ascent(ts);
        r.draw_text(ts, {tx, ty}, shown);
    }

 private:
    std::string title_, preview_icon_, preview_desc_;
    PreviewFn on_preview_;
    IosToggle *toggle_ = nullptr;
    float focus_t_ = 0.0f;
};

// ====================================================================================================
// SettingsChoiceRow: glass-outline pill with < Value > selector on the right
// ====================================================================================================
class SettingsChoiceRow : public View {
 public:
    SettingsChoiceRow(std::string title, std::vector<std::string> options, int initial, std::string preview_icon,
                      std::string preview_desc, std::function<void(Ui &, int)> on_change, PreviewFn on_preview)
        : title_(std::move(title)),
          options_(std::move(options)),
          index_(options_.empty() ? 0 : std::clamp(initial, 0, static_cast<int>(options_.size()) - 1)),
          preview_icon_(std::move(preview_icon)),
          preview_desc_(std::move(preview_desc)),
          on_change_(std::move(on_change)),
          on_preview_(std::move(on_preview)) {
        set_focusable(true);
        set_focus_ring(false);
        set_width(Dim::fill());
        accessible_label = title_;
        chev_l_light_ = &add<IconView>(icon_url("chevron-left"));
        chev_l_light_->set_opacity(0.75f);
        chev_l_dark_ = &add<IconView>(icon_url("chevron-left", true));
        chev_l_dark_->set_visible(false);
        chev_r_light_ = &add<IconView>(icon_url("chevron-right"));
        chev_r_light_->set_opacity(0.75f);
        chev_r_dark_ = &add<IconView>(icon_url("chevron-right", true));
        chev_r_dark_->set_visible(false);
    }

    bool handle_wheel(Ui &ui, float notches) { return on_wheel(ui, notches); }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size available) override {
        return {available.w > 0.0f ? available.w : kRightColW, kPillH};
    }

    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (options_.empty() || e.phase == wnk::input::Phase::Release) return false;
        int next = index_;
        if (e.action == wnk::input::Action::Left) {
            next = (index_ - 1 + static_cast<int>(options_.size())) % static_cast<int>(options_.size());
        } else if (e.action == wnk::input::Action::Right ||
                   (e.action == wnk::input::Action::Confirm && e.phase == wnk::input::Phase::Press)) {
            next = (index_ + 1) % static_cast<int>(options_.size());
        } else {
            return false;
        }
        if (next != index_) {
            index_ = next;
            if (on_change_) on_change_(ui, index_);
            invalidate();
        }
        return true;
    }

    void on_focus_changed(Ui &ui, bool focused) override {
        View::on_focus_changed(ui, focused);
        if (focused && on_preview_) on_preview_(preview_icon_, preview_desc_);
    }

    void layout_content(Ui &ui, const wnk::Rect &c) override {
        const float s = 1.0f + 0.02f * focus_t_;
        const float nw = c.w * s;
        const float right_x = c.cx() + nw * 0.5f - kPillPadX * s;
        const wnk::Rect rr{right_x - kChevSize, c.cy() - kChevSize * 0.5f, kChevSize, kChevSize};
        chev_r_light_->layout(ui, rr);
        chev_r_dark_->layout(ui, rr);
        const wnk::render::TextStyle vs{ui.theme().regular, kPillFont * s, theme::kTextSecondary};
        const std::string val = options_.empty() ? std::string() : options_[static_cast<size_t>(index_)];
        const float vw = ui.renderer().measure_text(vs, val);
        const wnk::Rect lr{right_x - (kChevSize + 8.0f) - vw - (kChevSize + 8.0f), c.cy() - kChevSize * 0.5f,
                           kChevSize, kChevSize};
        chev_l_light_->layout(ui, lr);
        chev_l_dark_->layout(ui, lr);
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        const float prev = focus_t_;
        focus_t_ += ((ui.is_focused(this) ? 1.0f : 0.0f) - focus_t_) * std::min(1.0f, dt / 0.16f);
        const bool dark = focus_t_ >= 0.45f;
        if (dark != dark_shown_) {
            dark_shown_ = dark;
            chev_l_light_->set_visible(!dark);
            chev_l_dark_->set_visible(dark);
            chev_r_light_->set_visible(!dark);
            chev_r_dark_->set_visible(dark);
        }
        if (std::fabs(focus_t_ - prev) > 0.001f) layout_content(ui, frame());
    }

    void draw(Ui &ui) override {
        const wnk::Rect base = frame();
        draw_glass_pill_bg(ui, base, focus_t_);
        auto &r = ui.renderer();
        const float s = 1.0f + 0.02f * focus_t_;
        const float nw = base.w * s, nh = base.h * s;
        const wnk::Rect f{base.cx() - nw * 0.5f, base.cy() - nh * 0.5f, nw, nh};
        const theme::Color fg = lerp_color(theme::kText, theme::kOnFocus, focus_t_);
        const theme::Color val_col = lerp_color(theme::kTextSecondary, theme::Color::hex(0x3A3D45FF), focus_t_);
        const wnk::render::TextStyle ts{ui.theme().bold, kPillFont * s, ui.fade(fg)};
        const wnk::render::TextStyle vs{ui.theme().regular, kPillFont * s, ui.fade(val_col)};

        const std::string val = options_.empty() ? std::string() : options_[static_cast<size_t>(index_)];
        const float vw = r.measure_text(vs, val);
        const float right_x = f.right() - kPillPadX * s - 24.0f;
        const float vy = f.y + (f.h - r.line_height(vs)) * 0.5f + r.ascent(vs);
        r.draw_text(vs, {right_x - vw, vy}, val);

        const float tx = f.x + kPillPadX * s;
        const float room = std::max(0.0f, right_x - vw - 44.0f - tx);
        std::string shown = title_;
        if (r.measure_text(ts, shown) > room) {
            const auto lines = Label::wrap(r, ts, shown, room, 1);
            shown = lines.empty() ? std::string() : lines.front();
        }
        const float ty = f.y + (f.h - r.line_height(ts)) * 0.5f + r.ascent(ts);
        r.draw_text(ts, {tx, ty}, shown);
    }

 private:
    std::string title_;
    std::vector<std::string> options_;
    int index_ = 0;
    std::string preview_icon_, preview_desc_;
    std::function<void(Ui &, int)> on_change_;
    PreviewFn on_preview_;
    IconView *chev_l_light_ = nullptr, *chev_l_dark_ = nullptr;
    IconView *chev_r_light_ = nullptr, *chev_r_dark_ = nullptr;
    bool dark_shown_ = false;
    float focus_t_ = 0.0f;
};

// ====================================================================================================
// SettingsScrollList: single-column transform-based vertical scroller on the right half
// ====================================================================================================
class SettingsScrollList : public View {
 public:
    SettingsScrollList() = default;

    bool clips_children() const override { return true; }
    wnk::Point scroll_offset() const override { return {0.0f, scroll_y_}; }

    void set_scroll_target(float y, bool immediate = false) {
        scroll_target_ = std::clamp(y, 0.0f, max_scroll_);
        if (immediate) scroll_y_ = scroll_target_;
    }

    bool handle_wheel(Ui &ui, float notches) { return on_wheel(ui, notches); }

 protected:
    void layout_content(Ui &ui, const wnk::Rect &c) override {
        const float pad_x = 14.0f;  // room for 1.02x focus scale without horizontal clipping
        const float w = std::max(0.0f, c.w - pad_x * 2.0f);
        float y = c.y + 8.0f;
        for (auto &child : children()) {
            const wnk::Size sz = child->measure(ui, {w, 9999.0f});
            child->layout(ui, {c.x + pad_x, y, w, sz.h});
            y += sz.h + kRowGap;
        }
        const float total_h = (y - c.y) + kListBottomPad;
        max_scroll_ = std::max(0.0f, total_h - c.h);
        scroll_target_ = std::clamp(scroll_target_, 0.0f, max_scroll_);
        scroll_y_ = std::clamp(scroll_y_, 0.0f, max_scroll_);
    }

    void on_descendant_focused(Ui &ui, View *child, View *) override {
        if (ui.focus_source() == FocusSource::Pointer) return;
        const wnk::Rect c = frame();
        const wnk::Rect cf = child->frame();
        const float rel_top = cf.y - c.y - 12.0f;
        const float rel_bot = cf.bottom() - c.y + kListBottomPad;
        // Check if child is the last focusable row (so trailing non-focusable info labels scroll into view too).
        bool has_focusable_after = false;
        bool seen_child = false;
        for (const auto &ch : children()) {
            if (ch.get() == child) {
                seen_child = true;
                continue;
            }
            if (seen_child && ch->focusable()) {
                has_focusable_after = true;
                break;
            }
        }
        float st = scroll_target_;
        if (rel_top <= 8.0f) st = 0.0f;
        else if (!has_focusable_after) st = max_scroll_;
        else if (rel_top < st) st = rel_top;
        else if (rel_bot > st + c.h) st = rel_bot - c.h;
        set_scroll_target(st, false);
    }

    bool on_wheel(Ui &, float notches) override {
        set_scroll_target(scroll_target_ - notches * 72.0f, true);
        return true;
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        scroll_y_ += (scroll_target_ - scroll_y_) * std::min(1.0f, dt * 14.0f);
    }

 private:
    float scroll_y_ = 0.0f;
    float scroll_target_ = 0.0f;
    float max_scroll_ = 0.0f;
};

// ====================================================================================================
// SettingsPickerDropdown: shared MorphDropdown used for multi-select Settings popups
// ====================================================================================================
class SettingsPickerDropdown : public MorphDropdown {
 public:
    using ApplyFn = std::function<void(const std::set<size_t> &)>;

    explicit SettingsPickerDropdown(View &fallback_anchor) : MorphDropdown(fallback_anchor, 28.0f) {
        header_ = &body().add<PickerHeaderView>();
        list_ = &body().add<ScrollList>(56.0f, 8.0f, 6.0f);
        chev_up_ = &body().add<IconView>(icon_url("chevron-up"));
        chev_up_->set_visible(false);
        chev_down_ = &body().add<IconView>(icon_url("chevron-down"));
        chev_down_->set_visible(false);
        set_on_open_changed([this](bool open) {
            if (!open) {
                if (active_pill_) {
                    active_pill_->set_keep_focused_look(false);
                    active_pill_ = nullptr;
                }
                if (on_apply_) {
                    auto fn = std::move(on_apply_);
                    on_apply_ = nullptr;
                    fn(selected_);
                }
            }
        });
    }

    SettingsPillRow *active_pill() const { return active_pill_; }

    void open_multi(Ui &ui, SettingsPillRow &pill, std::string title, std::string subtitle,
                    std::vector<std::string> items, std::set<size_t> selected, ApplyFn on_apply) {
        if (is_open() && active_pill_ == &pill) {
            close_morph(ui);
            return;
        }
        if (is_open()) {
            close_morph(ui);
        }
        active_pill_ = &pill;
        active_pill_->set_keep_focused_look(true);
        set_anchor(&pill);
        header_->set(std::move(title), std::move(subtitle));
        selected_ = std::move(selected);
        on_apply_ = std::move(on_apply);

        rows_.clear();
        list_->clear_children();
        View *first_sel = nullptr, *first_row = nullptr;
        size_t first_sel_idx = 0;
        for (size_t i = 0; i < items.size(); ++i) {
            const bool on = selected_.count(i) > 0;
            auto &r = list_->add<OptionRow>(items[i], "", on, [this, i](Ui &) {
                if (selected_.count(i)) selected_.erase(i);
                else selected_.insert(i);
                if (i < rows_.size()) rows_[i]->set_selected(selected_.count(i) > 0);
            });
            r.set_pill_selected_style(true);
            rows_.push_back(&r);
            if (!first_row) first_row = &r;
            if (on && !first_sel) {
                first_sel = &r;
                first_sel_idx = i;
            }
        }
        list_->set_items_count(rows_.size());
        if (first_sel) list_->request_initial_scroll(first_sel_idx);
        open_morph(ui);
        if (first_sel) ui.focus(first_sel);
        else if (first_row) ui.focus(first_row);
    }

    void open_single(Ui &ui, SettingsPillRow &pill, std::string title, std::string subtitle,
                     std::vector<std::string> items, size_t selected_idx,
                     std::function<void(Ui &, size_t)> on_pick) {
        if (is_open() && active_pill_ == &pill) {
            close_morph(ui);
            return;
        }
        if (is_open()) close_morph(ui);
        active_pill_ = &pill;
        active_pill_->set_keep_focused_look(true);
        set_anchor(&pill);
        header_->set(std::move(title), std::move(subtitle));
        selected_.clear();
        on_apply_ = nullptr;
        rows_.clear();
        list_->clear_children();
        View *first_sel = nullptr, *first_row = nullptr;
        for (size_t i = 0; i < items.size(); ++i) {
            const bool on = (i == selected_idx);
            auto &r = list_->add<OptionRow>(items[i], on ? "check" : "", on, [this, i, on_pick](Ui &u) {
                close_morph(u);
                if (on_pick) on_pick(u, i);
            });
            r.set_pill_selected_style(true);
            rows_.push_back(&r);
            if (!first_row) first_row = &r;
            if (on) first_sel = &r;
        }
        list_->set_items_count(rows_.size());
        if (first_sel) list_->request_initial_scroll(selected_idx);
        open_morph(ui);
        if (first_sel) ui.focus(first_sel);
        else if (first_row) ui.focus(first_row);
    }

    bool handle_wheel(Ui &ui, float notches) { return on_wheel(ui, notches); }

 protected:
    wnk::Rect compute_target_rect() const override {
        const wnk::Rect a = anchor().screen_rect();
        const float w = std::max(520.0f, a.w);
        const float x = std::min(a.x, 1920.0f - theme::kSafeX - w);
        const float content_h = 112.0f + static_cast<float>(std::max<size_t>(1, rows_.size())) * 56.0f + 12.0f;
        const float space_below = std::max(0.0f, 1080.0f - 40.0f - (a.bottom() + 8.0f));
        const float space_above = std::max(0.0f, (a.y - 8.0f) - 160.0f);
        if (space_below >= std::min(content_h, 240.0f) || space_below >= space_above) {
            const float h = std::min(content_h, space_below);
            return {x, a.bottom() + 8.0f, w, h};
        }
        const float h = std::min(content_h, space_above);
        return {x, a.y - 8.0f - h, w, h};
    }

    void layout_body(Ui &ui, const wnk::Rect &tgt) override {
        const float px = 24.0f, py = 20.0f;
        const float x = tgt.x + px;
        const float w = std::max(0.0f, tgt.w - px * 2.0f);
        header_->layout(ui, {x, tgt.y + py, w, 68.0f});
        const float ly = tgt.y + py + 76.0f;
        const float lh = std::max(56.0f, tgt.bottom() - py - ly);
        const wnk::Rect lr{x, ly, w, lh};
        list_->layout(ui, lr);
        const float csz = 20.0f;
        chev_up_->layout(ui, {lr.cx() - csz * 0.5f, lr.y + 2.0f, csz, csz});
        chev_down_->layout(ui, {lr.cx() - csz * 0.5f, lr.bottom() - 2.0f - csz, csz, csz});
    }

    void update_body(Ui &, float, float content_a) override {
        const bool show = content_a > 0.05f;
        chev_up_->set_visible(show && list_->can_scroll_up());
        chev_down_->set_visible(show && list_->can_scroll_down());
    }

    bool on_wheel(Ui &ui, float notches) override {
        if (!is_open()) return false;
        return list_->handle_wheel(ui, notches);
    }

 private:
    class PickerHeaderView : public View {
     public:
        void set(std::string title, std::string sub) {
            title_ = std::move(title);
            sub_ = std::move(sub);
        }

        bool handle_wheel(Ui &ui, float notches) { return on_wheel(ui, notches); }

 protected:
        void draw(Ui &ui) override {
            auto &r = ui.renderer();
            const wnk::Rect f = frame();
            const wnk::render::TextStyle tfg{ui.theme().bold, theme::kHeadline, ui.fade(theme::kText)};
            r.draw_text(tfg, {f.x, f.y + r.ascent(tfg)}, title_);
            const wnk::render::TextStyle sfg{ui.theme().regular, theme::kMicro,
                                             ui.fade(theme::kText.with_alpha(0.80f))};
            r.draw_text(sfg, {f.x, f.y + r.line_height(tfg) + 4.0f + r.ascent(sfg)}, sub_);
            r.fill_rect({f.x, f.bottom() - 1.0f, f.w, 1.0f}, ui.fade(theme::kText.with_alpha(0.45f)), 0.0f);
        }

     private:
        std::string title_, sub_;
    };

    SettingsPillRow *active_pill_ = nullptr;
    PickerHeaderView *header_ = nullptr;
    ScrollList *list_ = nullptr;
    IconView *chev_up_ = nullptr;
    IconView *chev_down_ = nullptr;
    std::vector<OptionRow *> rows_;
    std::set<size_t> selected_;
    ApplyFn on_apply_;
};

class SettingsContentLayer : public View {
 protected:
    void layout_content(Ui &, const wnk::Rect &) override {}
};

// ====================================================================================================
// SettingsScreen
// ====================================================================================================
SettingsScreen::SettingsScreen(app::Services &s) : Screen("Settings"), s_(s) {
    name = "settings";
    content_layer_ = &add<SettingsContentLayer>();
    title_ = &content_layer_->add<Label>("Settings", TextRole::Title);
    title_->set_font_size(theme::kDisplay).set_bold(true).set_color(theme::kText);

    preview_ = &content_layer_->add<SettingsPreviewPanel>();
    list_ = &content_layer_->add<SettingsScrollList>();
    auto *st = s_.settings;
    auto on_prev = [this](const std::string &icon, const std::string &desc) { preview_->set_preview(icon, desc); };

    // (no header) Extensions
    auto *ext = &list_->add<SettingsPillRow>(
        "Extensions", "", "preview-extensions", "Repositories and plugins",
        [this](Ui &ui) { s_.router->open_extensions(ui); }, on_prev);
    ext->name = "settings.extensions";
    first_ = ext;

    // PROFILES
    list_->add<SettingsGroupHeader>("Profiles");
    profiles_ = &list_->add<SettingsPillRow>(
        "Profiles", "", "preview-profiles", "Switch or manage viewer profiles",
        [this](Ui &ui) { s_.router->open_profiles(ui); }, on_prev);
    profiles_->name = "settings.profiles";
    list_->add<SettingsToggleRow>(
            "Choose a profile at start", !st->get_bool(settings::kSkipProfileSelect, false), "preview-profile-start",
            "With more than one profile; a profile with a PIN always asks",
            [st](Ui &, bool on) { st->set(settings::kSkipProfileSelect, !on); }, on_prev)
        .name = "settings.profile_start";

    // PROVIDERS
    list_->add<SettingsGroupHeader>("Providers");
    langs_ = &list_->add<SettingsPillRow>(
        "Provider languages", "", "preview-globe", "Filter providers by language",
        [this](Ui &ui) { choose_languages(ui); }, on_prev);
    langs_->name = "settings.langs";
    media_ = &list_->add<SettingsPillRow>(
        "Preferred media", "", "preview-media", "Which sources Home and Search use",
        [this](Ui &ui) { choose_media(ui); }, on_prev);
    media_->name = "settings.media";
    list_->add<SettingsPillRow>(
            "Test extensions", "", "preview-test", "Check which providers load and answer",
            [this](Ui &ui) { s_.router->open_provider_tests(ui); }, on_prev)
        .name = "settings.tests";

    // NETWORK
    list_->add<SettingsGroupHeader>("Network");
    {
        std::vector<std::string> names;
        for (const auto &d : settings::dns_choices()) names.push_back(d.name);
        auto &c = list_->add<SettingsChoiceRow>(
            "DNS over HTTPS", names, settings::dns_index(settings::dns_value(*st)), "preview-shield",
            "Useful for bypassing ISP blocks. Applies to plugins' requests",
            [this, st](Ui &, int i) {
                const int v = settings::dns_choices()[static_cast<size_t>(i)].value;
                st->set(settings::kDns, v);
                runtime::send_dns(*s_.runtime, v);
            },
            on_prev);
        c.name = "settings.dns";
    }
    proxies_ = &list_->add<SettingsPillRow>(
        "Proxies", "", "preview-shield",
        "Per provider: send its videos through a free proxy in a chosen country, or your own proxy server",
        [this](Ui &ui) { open_proxies(ui); }, on_prev);
    proxies_->name = "settings.proxies";

    // PLAYER
    list_->add<SettingsGroupHeader>("Player");
    {
        std::vector<std::string> names;
        int sel = 0;
        const int cur = settings::preferred_max_height(*st);
        for (size_t i = 0; i < settings::quality_choices().size(); i++) {
            const int q = settings::quality_choices()[i];
            names.push_back(runtime::quality_label(q));
            if (q == cur) sel = static_cast<int>(i);
        }
        auto &c = list_->add<SettingsChoiceRow>(
            "Preferred quality", names, sel, "preview-gear", "Highest resolution picked from adaptive streams",
            [st](Ui &, int i) { st->set(settings::kQualityPref, settings::quality_choices()[static_cast<size_t>(i)]); },
            on_prev);
        c.name = "settings.quality";
    }
    list_->add<SettingsToggleRow>(
            "Prefer Dolby Vision", settings::prefer_dolby_vision(*st), "preview-gear",
            s_.device.dolby_vision == true
                ? "Prioritize Dolby Vision streams (supported by this TV)"
                : (s_.device.dolby_vision == false ? "Prioritize Dolby Vision streams (not supported by this TV display)"
                                                   : "Prioritize Dolby Vision streams when available"),
            [st](Ui &, bool on) { st->set(settings::kPreferDolbyVision, on); }, on_prev)
        .name = "settings.dolby_vision";
    list_->add<SettingsToggleRow>(
            "Prefer Dolby Atmos", settings::prefer_dolby_atmos(*st), "preview-gear",
            s_.device.dolby_atmos == true
                ? "Enable immersive audio pass-through (supported by this TV)"
                : (s_.device.dolby_atmos == false ? "Enable immersive audio pass-through (not supported by this TV)"
                                                  : "Enable immersive audio pass-through when available"),
            [st](Ui &, bool on) { st->set(settings::kPreferDolbyAtmos, on); }, on_prev)
        .name = "settings.dolby_atmos";
    list_->add<SettingsToggleRow>(
            "Autoplay next episode", st->get_bool(settings::kAutoplayNext, true), "preview-gear",
            "Automatically start the next episode at the end",
            [st](Ui &, bool on) { st->set(settings::kAutoplayNext, on); }, on_prev)
        .name = "settings.autoplay";
    list_->add<SettingsChoiceRow>(
            "Seek time with controls shown", seek_options(), seek_index(st->get_int(settings::kSeekOn, 10)),
            "preview-gear", "Skip step when player controls are visible",
            [st](Ui &, int i) { st->set(settings::kSeekOn, kSeekValues[i]); }, on_prev)
        .name = "settings.seek_on";
    list_->add<SettingsChoiceRow>(
            "Seek time with controls hidden", seek_options(), seek_index(st->get_int(settings::kSeekOff, 10)),
            "preview-gear", "Skip step when player controls are hidden",
            [st](Ui &, int i) { st->set(settings::kSeekOff, kSeekValues[i]); }, on_prev)
        .name = "settings.seek_off";

    // SUBTITLES
    list_->add<SettingsGroupHeader>("Subtitles");
    {
        std::vector<std::string> names;
        int sel = 0;
        const std::string cur = settings::subtitle_language(*st);
        for (size_t i = 0; i < settings::subtitle_languages().size(); i++) {
            names.push_back(settings::subtitle_languages()[i].name);
            if (settings::subtitle_languages()[i].tag == cur) sel = static_cast<int>(i);
        }
        auto &c = list_->add<SettingsChoiceRow>(
            "Auto-select language", names, sel, "preview-subtitles",
            "Subtitles in this language turn on when a video has them",
            [st](Ui &, int i) { st->set(settings::kSubtitleLang, settings::subtitle_languages()[static_cast<size_t>(i)].tag); },
            on_prev);
        c.name = "settings.sub_lang";
        std::vector<std::string> sizes;
        int size_sel = 1;
        for (int i = 0; i < 6; i++) {
            sizes.push_back(std::to_string(kSubtitleSizes[i]) + " %");
            if (kSubtitleSizes[i] == st->get_int(settings::kSubtitleSize, 100)) size_sel = i;
        }
        list_->add<SettingsChoiceRow>(
                "Text size", sizes, size_sel, "preview-subtitles", "Subtitle font size",
                [st](Ui &, int i) { st->set(settings::kSubtitleSize, kSubtitleSizes[i]); }, on_prev)
            .name = "settings.sub_size";
        list_->add<SettingsToggleRow>(
                "Dark box behind the text", st->get_bool(settings::kSubtitleBox, false), "preview-subtitles",
                "Show a dark background box behind subtitle lines",
                [st](Ui &, bool on) { st->set(settings::kSubtitleBox, on); }, on_prev)
            .name = "settings.sub_box";
    }

    // LAYOUT
    list_->add<SettingsGroupHeader>("Layout");
    list_->add<SettingsToggleRow>(
            "Show cast in details", st->get_bool(settings::kShowCast, true), "preview-gear",
            "Display cast members on title details pages",
            [st](Ui &, bool on) { st->set(settings::kShowCast, on); }, on_prev)
        .name = "settings.cast";

    // SEARCH
    list_->add<SettingsGroupHeader>("Search");
    list_->add<SettingsPillRow>(
            "Clear search history", "", "preview-search", "Remove saved search queries for this profile",
            [st](Ui &ui) {
                st->set(settings::kSearchHistory, "[]");
                ui.toast("Search history cleared.");
            },
            on_prev)
        .name = "settings.clear_history";
    list_->add<SettingsToggleRow>(
            "Search suggestions while typing", st->get_bool(settings::kSearchSuggestions, true), "preview-search",
            "Show search suggestions while typing",
            [st](Ui &, bool on) { st->set(settings::kSearchSuggestions, on); }, on_prev)
        .name = "settings.search_suggestions";
    list_->add<SettingsPillRow>(
            "Clear watch history", "Continue Watching", "preview-search", "Clear Continue Watching entries for this profile",
            [this](Ui &ui) { confirm_clear_watch_history(ui, s_); }, on_prev)
        .name = "settings.clear_watch_history";

    // POSTERS (TMDB)
    list_->add<SettingsGroupHeader>("Posters");
    {
        const bool tmdb_on = st->get_bool(settings::kTmdbEnabled, false);
        const std::string tmdb_key = st->get_string(settings::kTmdbApiKey, "");
        auto &isl = list_->add<SettingsTmdbIslandRow>(
            tmdb_on && !tmdb_key.empty(), tmdb_key,
            [this, st](Ui &ui, bool on) {
                const std::string cur_key = st->get_string(settings::kTmdbApiKey, "");
                if (on) {
                    if (cur_key.empty()) {
                        open_tmdb_key_popup(ui, true);
                    } else {
                        st->set(settings::kTmdbEnabled, true);
                        refresh();
                        net::TmdbService::shared().verify_key(
                            s_.http, cur_key, life_.weak(),
                            core::guarded(life_.weak(), [this, st](bool ok, const std::string &, bool net_err) {
                                if (!ok && !net_err) {
                                    st->set(settings::kTmdbEnabled, false);
                                    refresh();
                                    if (Ui *u = this->ui()) open_tmdb_key_popup(*u, true);
                                }
                            }));
                    }
                } else {
                    st->set(settings::kTmdbEnabled, false);
                    refresh();
                }
            },
            [this](Ui &ui) { open_tmdb_key_popup(ui, false); }, on_prev);
        isl.name = "settings.tmdb_toggle";
        tmdb_island_ = &isl;

        tmdb_plugins_ = &list_->add<SettingsPillRow>(
            "Plugins that use TMDB", "", "preview-puzzle",
            "Choose which plugins use TMDB for hero posters, title logos and details. Some plugins, like StreamPlay, "
            "already load TMDB data themselves.",
            [this](Ui &ui) { choose_tmdb_plugins(ui); }, on_prev);
        tmdb_plugins_->name = "settings.tmdb_plugins";
        tmdb_plugins_->set_visible(tmdb_on && !tmdb_key.empty());
    }

    // ABOUT
    list_->add<SettingsGroupHeader>("About");
    app_icon_ = &list_->add<SettingsPillRow>(
        "Change app icon", "Smoke", "preview-gear", "Choose the launcher icon style",
        [this](Ui &ui) { s_.router->open_app_icons(ui); }, on_prev);
    app_icon_->name = "settings.app_icon";
    update_ = &list_->add<SettingsPillRow>(
        "Check for updates", std::string("Version ") + CSWEB_VERSION, "preview-gear",
        std::string("CSWeb TV ") + CSWEB_VERSION + " · runs CloudStream plugins on this TV",
        [this](Ui &ui) { check_for_updates(ui); }, on_prev);
    update_->name = "settings.check_updates";
    home_ = &list_->add<Label>("");
    home_->set_color(theme::kTextSecondary);
    runtime_ = &list_->add<Label>("");
    runtime_->set_color(theme::kTextSecondary).set_max_lines(3);
    auto &tmdb_attr = list_->add<Label>("This product uses the TMDB API but is not endorsed or certified by TMDB.");
    tmdb_attr.set_color(theme::kTextSecondary).set_max_lines(2);

    top_bar_ = &add<TopBar>(*s_.router, app::Router::Tab::Settings);
    picker_ = &add<SettingsPickerDropdown>(*ext);
    preview_->set_preview(ext->preview_icon(), ext->preview_desc());
    sub_ = s_.plugins_changed.subscribe([this] { refresh(); });
}

void SettingsScreen::layout_content(Ui &ui, const wnk::Rect &c) {
    // Lay out each child directly at its exact rect; TopBar MUST use its measured height (~116px)
    // so ProfileButton stays top-left and TopBar does not cover list_ or swallow wheel events.
    if (content_layer_) content_layer_->layout(ui, c);
    const wnk::Size tsz = title_->measure(ui, {800.0f, 120.0f});
    title_->layout(ui, {theme::kSafeX, 200.0f, tsz.w, tsz.h});
    preview_->layout(ui, {theme::kSafeX, 270.0f, 1920.0f - theme::kSafeX * 2.0f - kRightColW - 40.0f, 750.0f});
    list_->layout(ui, {1920.0f - theme::kSafeX - kRightColW, 200.0f, kRightColW, 840.0f});
    if (top_bar_) {
        const wnk::Size tbs = top_bar_->measure(ui, {c.w, c.h});
        top_bar_->layout(ui, {c.x, c.y, c.w, tbs.h});
    }
    if (picker_) picker_->layout(ui, c);
}

bool SettingsScreen::on_wheel(Ui &ui, float notches) {
    if (ui.top_dialog() != nullptr || (picker_ && picker_->is_open())) return false;
    return list_ ? list_->handle_wheel(ui, notches) : false;
}

void SettingsScreen::check_for_updates(Ui &ui) {
    if (checking_) return;
    if (s_.http == nullptr) {
        ui.toast("No network.");
        return;
    }
    checking_ = true;
    update_->set_value("Checking…");
    update_cancel_ = wnk::async::CancellationSource();
    wnk::net::HttpRequest req;
    req.url = core::update_manifest_url();
    req.timeout_ms = 15000;
    req.max_response_bytes = 64u << 10;
    const bool sent = s_.http->send(req, update_cancel_.token(), life_.weak(), [this](wnk::net::HttpResponse res) {
        checking_ = false;
        Ui *u = this->ui();
        const std::string latest = res.ok() ? core::manifest_version(res.body, core::release_app_id()) : std::string();
        if (latest.empty()) {
            WNK_LOGW("csweb", "update check: no release manifest (status %ld)", res.status);
            update_->set_value("Could not check");
            if (u) u->toast("Could not reach GitHub to check for updates.", 4000);
            return;
        }
        if (core::version_newer(latest, CSWEB_VERSION)) {
            update_->set_value("Version " + latest + " available");
            if (u) {
                u->toast("CSWeb TV " + latest + " is available (you have " + CSWEB_VERSION +
                             "). Update it from the Homebrew Channel, or get it at " + core::kReleasesPage + ".",
                         8000);
            }
        } else {
            update_->set_value(std::string("Up to date · ") + CSWEB_VERSION);
            if (u) u->toast("You have the latest version.");
        }
    });
    if (!sent) {
        checking_ = false;
        update_->set_value("Could not check");
    }
}

void SettingsScreen::on_show(Ui &ui) {
    Screen::on_show(ui);
    if (!shown_) ui.focus(first_);
    shown_ = true;
    refresh();
}

void SettingsScreen::on_hide(Ui &ui) {
    if (picker_ && picker_->is_open()) picker_->close_morph(ui);
    Screen::on_hide(ui);
}

void SettingsScreen::refresh() {
    const settings::Filters f = settings::read_filters(*s_.settings);
    if (f.langs.count(settings::kAllLanguages)) langs_->set_value("All languages");
    else langs_->set_value(join(std::vector<std::string>(f.langs.begin(), f.langs.end()), 4));
    std::vector<std::string> media;
    for (const auto &t : settings::tv_types()) {
        if (f.media.count(t)) media.push_back(t);
    }
    media_->set_value(f.media == settings::default_media() ? "All but NSFW" : media.empty() ? "Any" : join(media, 3));

    {
        const settings::ProxyRules rules = settings::read_proxy_rules(*s_.settings);
        if (rules.empty()) proxies_->set_value("Off");
        else if (rules.size() == 1) proxies_->set_value(rules.begin()->first + " · " + rule_label(rules.begin()->second));
        else proxies_->set_value(std::to_string(rules.size()) + " providers");
    }
    profiles_->set_value(s_.profiles.current().name + (s_.profiles.all().size() > 1 ? " · " + std::to_string(s_.profiles.all().size()) + " profiles" : ""));
    if (app_icon_) {
        const std::string ic = s_.settings->get_string(settings::kAppIcon, "smoke");
        app_icon_->set_value(ic == "interstellar" ? "Interstellar" : ic == "fog" ? "Fog" : "Smoke");
    }
    const std::string home = s_.settings->get_string(settings::kHomeProvider);
    home_->set_text("Home source: " + (home.empty() ? std::string("none chosen") : home) + " (change it on Home)");
    std::string state;
    switch (s_.runtime->state()) {
        case runtime::RuntimeClient::State::Stopped: state = "stopped"; break;
        case runtime::RuntimeClient::State::Starting: state = "starting"; break;
        case runtime::RuntimeClient::State::Ready: state = "running"; break;
        case runtime::RuntimeClient::State::Failed: state = "failed: " + s_.runtime->last_error(); break;
    }
    runtime_->set_text("Plugin runtime: " + state + " · " + std::to_string(s_.plugins->providers().size()) +
                       " providers loaded");
    if (tmdb_island_ && tmdb_plugins_) {
        const bool tmdb_on = s_.settings->get_bool(settings::kTmdbEnabled, false);
        const std::string tmdb_key = s_.settings->get_string(settings::kTmdbApiKey, "");
        const bool active = tmdb_on && !tmdb_key.empty();
        static_cast<SettingsTmdbIslandRow *>(tmdb_island_)->set_state(active, tmdb_key);
        tmdb_plugins_->set_visible(active);
        if (active) {
            std::vector<std::string> all_p;
            for (const auto &p : s_.plugins->providers()) {
                if (std::find(all_p.begin(), all_p.end(), p.name) == all_p.end()) all_p.push_back(p.name);
            }
            const auto sel = net::TmdbService::selected_plugins(*s_.settings, all_p);
            if (sel.empty()) tmdb_plugins_->set_value("None");
            else if (!all_p.empty() && sel.size() >= all_p.size()) tmdb_plugins_->set_value("All");
            else tmdb_plugins_->set_value(std::to_string(sel.size()) + " selected");
        }
        list_->invalidate();
    }
}

void SettingsScreen::open_tmdb_key_popup(Ui &ui, bool from_toggle) {
    const std::string old_key = s_.settings->get_string(settings::kTmdbApiKey, "");
    auto d = std::make_unique<GlassDialog>("TMDB API key",
                                           "Enter your TMDB API key (v3 key or v4 read access token).");
    Dialog *dlg = d.get();
    d->body().set_gap(12.0f);
    auto &tf = d->body().add<ProxyPillTextField>("v3 API key or v4 Bearer token");
    tf.set_text(old_key);
    auto &err_lbl = d->body().add<Label>("");
    err_lbl.set_color(theme::Color::hex(0xFF7B7BFF)).set_max_lines(2);
    err_lbl.set_visible(false);
    TextField *tfp = &tf;
    Label *errp = &err_lbl;
    auto verifying = std::make_shared<bool>(false);

    PillButton &cancel = d->add_outline_button(
        "Cancel",
        [this, from_toggle](Ui &) {
            if (from_toggle) s_.settings->set(settings::kTmdbEnabled, false);
            refresh();
        },
        false);
    PillButton &save = d->add_outline_button("Save", [](Ui &) {}, true);
    PillButton *save_ptr = &save;
    save.set_on_click([this, dlg, tfp, errp, verifying, save_ptr](Ui &) {
        if (*verifying) return;
        const std::string candidate = tfp->text();
        *verifying = true;
        save_ptr->set_text("Verifying…");
        errp->set_visible(false);
        net::TmdbService::shared().verify_key(
            s_.http, candidate, life_.weak(),
            core::guarded(life_.weak(), [this, dlg, candidate, errp, verifying, save_ptr](
                                            bool ok, const std::string &err, bool) {
                *verifying = false;
                if (Ui *u = this->ui(); u && u->top_dialog() == dlg) {
                    save_ptr->set_text("Save");
                    if (!ok) {
                        errp->set_text(err);
                        errp->set_visible(true);
                        return;
                    }
                    s_.settings->set(settings::kTmdbApiKey, candidate);
                    s_.settings->set(settings::kTmdbEnabled, true);
                    refresh();
                    dlg->dismiss(*u);
                    u->toast("TMDB API key verified and enabled.");
                }
            }));
    });
    ui.show_dialog(std::move(d));
    ui.focus(&cancel);
}

void SettingsScreen::choose_tmdb_plugins(Ui &ui) {
    std::vector<std::string> names;
    for (const auto &p : s_.plugins->providers()) {
        if (std::find(names.begin(), names.end(), p.name) == names.end()) names.push_back(p.name);
    }
    if (names.empty()) {
        ui.toast("No providers loaded.");
        return;
    }
    const std::set<std::string> cur = net::TmdbService::selected_plugins(*s_.settings, names);
    std::set<size_t> checked_idx;
    for (size_t i = 0; i < names.size(); ++i) {
        if (cur.count(names[i]) > 0) checked_idx.insert(i);
    }
    if (!picker_ || !tmdb_plugins_) return;
    picker_->open_multi(ui, *tmdb_plugins_, "Plugins that use TMDB",
                        "Choose which plugins load TMDB posters, logos, and cast on Home hero & Details.",
                        names, checked_idx, [this, names](const std::set<size_t> &sel) {
                            std::set<std::string> out;
                            for (size_t i : sel) out.insert(names[i]);
                            std::set<std::string> seen =
                                settings::get_set(*s_.settings, settings::kTmdbPluginsSeen, {});
                            for (const auto &n : names) seen.insert(n);
                            settings::put_set(*s_.settings, settings::kTmdbPlugins, out);
                            settings::put_set(*s_.settings, settings::kTmdbPluginsSeen, seen);
                            s_.settings->set(settings::kTmdbPluginsInit, true);
                            refresh();
                        });
}

void SettingsScreen::choose_languages(Ui &ui) {
    // SettingsProviders: "All languages" first, then the languages of the loaded providers.
    std::vector<std::string> tags = {settings::kAllLanguages};
    for (const auto &p : s_.plugins->providers()) {
        if (!p.lang.empty() && std::find(tags.begin(), tags.end(), p.lang) == tags.end()) tags.push_back(p.lang);
    }
    std::sort(tags.begin() + 1, tags.end());
    std::vector<std::string> names;
    for (const auto &t : tags) names.push_back(t == settings::kAllLanguages ? "All languages" : t);
    const auto cur = settings::read_filters(*s_.settings).langs;
    std::set<size_t> checked;
    for (size_t i = 0; i < tags.size(); i++) {
        if (cur.count(tags[i])) checked.insert(i);
    }
    if (!picker_ || !langs_) return;
    picker_->open_multi(ui, *langs_, "Provider languages", "Choose which provider languages to show.", names, checked,
                        [this, tags](const std::set<size_t> &sel) {
                            std::set<std::string> out;
                            for (size_t i : sel) out.insert(tags[i]);
                            settings::put_set(*s_.settings, settings::kProviderLangs, out);
                            refresh();
                        });
}

void SettingsScreen::open_proxies(Ui &ui, const std::string &focus) {
    // Every loaded provider, plus any with a rule whose plugin is not loaded now (kept).
    std::vector<std::string> names;
    for (const auto &p : s_.plugins->providers()) {
        if (std::find(names.begin(), names.end(), p.name) == names.end()) names.push_back(p.name);
    }
    const settings::ProxyRules rules = settings::read_proxy_rules(*s_.settings);
    for (const auto &[name, r] : rules) {
        if (std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
    }
    if (names.empty()) {
        ui.toast("No providers are loaded.");
        return;
    }
    std::vector<std::string> labels;
    labels.reserve(names.size());
    size_t sel = 0;
    for (size_t i = 0; i < names.size(); ++i) {
        const auto it = rules.find(names[i]);
        labels.push_back(names[i] + "\t" + (it == rules.end() ? std::string("Direct") : rule_label(it->second)) + "  >");
    }
    if (!picker_ || !proxies_) return;
    picker_->open_single(ui, *proxies_, "Proxies", "Choose a provider to change how its videos are fetched.",
                         std::move(labels), SIZE_MAX, [this, names](Ui &u, size_t idx) {
                             if (idx < names.size()) open_proxy_rule(u, names[idx]);
                         });
}

void SettingsScreen::open_proxy_rule(Ui &ui, const std::string &provider) {
    const settings::ProxyRule cur = settings::proxy_rule_for(*s_.settings, provider);
    auto d = std::make_unique<GlassDialog>(provider, "Now: " + rule_label(cur) + ".");
    auto apply = [this, provider](Ui &u, const settings::ProxyRule &r) {
        settings::set_proxy_rule(*s_.settings, provider, r);
        refresh();
        open_proxies(u, provider);
    };
    PillButton &cancel = d->add_outline_button("Cancel", [this, provider](Ui &u) { open_proxies(u, provider); }, false);
    d->add_outline_button("Direct", [apply](Ui &u) { apply(u, settings::ProxyRule{}); },
                          cur.type == settings::ProxyRule::Type::Off)
        .name = "proxy.direct";
    d->add_outline_button("Free proxy", [this, provider, cur, apply](Ui &u) {
        auto cd = std::make_unique<GlassDialog>(provider + ": proxy country", "Choose a country for the free proxy.");
        Dialog *cdlg = cd.get();
        auto &scroll = cd->body().add<ScrollView>();
        scroll.set_height(Dim::fixed(440.0f));
        scroll.set_width(Dim::fixed(GlassDialog::kContentWidth));
        auto &col = scroll.add<Column>(8.0f);
        View *sel_v = nullptr;
        for (size_t i = 0; i < std::size(kProxyCountries); i++) {
            const bool active = (cur.type == settings::ProxyRule::Type::Free && cur.country == kProxyCountries[i].code);
            auto &b = col.add<PillButton>(kProxyCountries[i].name, active ? "check" : "", PillButton::Style::Glass,
                                          [cdlg, apply, i](Ui &v) {
                                              cdlg->dismiss(v);
                                              settings::ProxyRule r;
                                              r.type = settings::ProxyRule::Type::Free;
                                              r.country = kProxyCountries[i].code;
                                              apply(v, r);
                                          },
                                          56);
            b.set_outline_style(true, active);
            if (active) sel_v = &b;
        }
        PillButton &cc = cd->add_outline_button("Back", [this, provider](Ui &v) { open_proxy_rule(v, provider); }, false);
        u.show_dialog(std::move(cd));
        u.focus(sel_v ? sel_v : &cc);
    }, cur.type == settings::ProxyRule::Type::Free).name = "proxy.free";
    d->add_outline_button("My proxy", [this, provider, cur](Ui &u) { open_personal_proxy(u, provider, cur); },
                          cur.type == settings::ProxyRule::Type::Personal)
        .name = "proxy.mine";
    ui.show_dialog(std::move(d));
    ui.focus(&cancel);
}

void SettingsScreen::open_personal_proxy(Ui &ui, const std::string &provider, const settings::ProxyRule &cur) {
    auto d = std::make_unique<GlassDialog>(provider + ": my proxy",
                                           "The proxy's address with its port, like socks5://1.2.3.4:1080 or "
                                           "1.2.3.4:8080 (HTTP). Login only if it needs one.");
    Dialog *dlg = d.get();
    d->body().set_gap(14.0f);
    auto &addr = d->body().add<ProxyPillTextField>("socks5://host:port or host:port");
    addr.name = "proxy.mine.address";
    if (cur.type == settings::ProxyRule::Type::Personal) {
        // The saved address without its login (the login fields start empty; leaving them empty
        // keeps the saved login).
        std::string scheme = cur.url.substr(0, cur.url.find("://") + 3);
        addr.set_text(scheme + net::proxy_label(cur.url));
    }
    auto &user = d->body().add<ProxyPillTextField>("Username (optional)");
    user.name = "proxy.mine.user";
    auto &pass = d->body().add<ProxyPillTextField>("Password (optional)");
    pass.set_password(true);
    pass.name = "proxy.mine.password";
    TextField *a = &addr, *us = &user, *pw = &pass;
    auto save = [this, provider, cur, a, us, pw](Ui &u) {
        std::string typed = a->text();
        std::string login = url_login(us->text(), pw->text());
        if (login.empty() && cur.type == settings::ProxyRule::Type::Personal) {
            const size_t s = cur.url.find("://"), at = cur.url.rfind('@');
            if (s != std::string::npos && at != std::string::npos && at > s) login = cur.url.substr(s + 3, at - s - 3);
        }
        if (!login.empty()) {
            const size_t s = typed.find("://");
            typed = s == std::string::npos ? login + "@" + typed : typed.substr(0, s + 3) + login + "@" + typed.substr(s + 3);
        }
        std::string url, error;
        if (!settings::normalize_proxy_url(typed, &url, &error)) {
            u.toast(error, 4000);
            open_personal_proxy(u, provider, cur);
            return;
        }
        settings::ProxyRule r;
        r.type = settings::ProxyRule::Type::Personal;
        r.url = url;
        settings::set_proxy_rule(*s_.settings, provider, r);
        refresh();
        u.toast("Saved: " + provider + " uses " + net::proxy_label(url), 2500);
        open_proxies(u, provider);
    };
    addr.set_on_submit([us](Ui &u, const std::string &) { u.focus(us); });
    user.set_on_submit([pw](Ui &u, const std::string &) { u.focus(pw); });
    pass.set_on_submit([save, dlg](Ui &u, const std::string &) {
        dlg->dismiss(u);
        save(u);
    });
    d->add_outline_button("Cancel", [this, provider](Ui &u) { open_proxies(u, provider); }, false);
    d->add_outline_button("Save", save, true).name = "proxy.mine.save";
    ui.show_dialog(std::move(d));
    ui.focus(a);
}

void SettingsScreen::choose_media(Ui &ui) {
    // Every TvType, stored as ordinals (prefer_media_type_key_2).
    const auto cur = settings::read_filters(*s_.settings).media;
    std::set<size_t> checked;
    for (size_t i = 0; i < settings::tv_types().size(); i++) {
        if (cur.count(settings::tv_types()[i])) checked.insert(i);
    }
    if (!picker_ || !media_) return;
    picker_->open_multi(ui, *media_, "Preferred media", "Choose which media types to show.", settings::tv_types(),
                        checked, [this](const std::set<size_t> &sel) {
                            std::set<std::string> out;
                            for (size_t i : sel) out.insert(std::to_string(i));
                            settings::put_set(*s_.settings, settings::kPreferMediaTypes, out);
                            refresh();
                        });
}

}  // namespace csweb::ui
