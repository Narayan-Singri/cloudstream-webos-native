// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/widgets/profile_avatar.hpp"

#include "ui/theme/theme.hpp"
#include "ui/widgets/icons.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace csweb::ui {

using namespace wnk::ui;

namespace {
constexpr float kGrow = 1.04f;
constexpr float kNameGap = 24.0f;
constexpr float kNameH = 44.0f;
constexpr float kManageBadgeSize = 44.0f;

struct ArtEntry {
    bool requested = false;
    bool ready = false;
    wnk::image::ImageTicket ticket = 0;
    std::shared_ptr<wnk::image::ImageRGBA> masked;
    wnk::render::TextureId tex = wnk::render::kNoTexture;
    wnk::render::Renderer *renderer = nullptr;
};

struct ArtCache {
    std::map<int, ArtEntry> entries;
    wnk::async::Lifetime life;
};

ArtCache &art_cache() {
    static ArtCache cache;
    return cache;
}

std::shared_ptr<wnk::image::ImageRGBA> mask_circle_rgba(const wnk::image::ImageRGBA &src) {
    const int w = src.width, h = src.height;
    auto out = std::make_shared<wnk::image::ImageRGBA>();
    out->width = w;
    out->height = h;
    out->pixels = src.pixels;
    const float cx = (w - 1) * 0.5f;
    const float cy = (h - 1) * 0.5f;
    const float rad = std::min(w, h) * 0.5f - 0.5f;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const float dx = x - cx, dy = y - cy;
            const float d = std::sqrt(dx * dx + dy * dy);
            const float cov = std::clamp(rad + 0.5f - d, 0.0f, 1.0f);
            uint8_t *px = &out->pixels[(static_cast<size_t>(y) * w + x) * 4];
            px[3] = static_cast<uint8_t>(std::lround(static_cast<float>(px[3]) * cov));
        }
    }
    return out;
}

void ensure_art_requested(int art_id) {
    const int id = std::clamp(art_id, 1, profiles::kArtCount);
    auto &cache = art_cache();
    auto &e = cache.entries[id];
    if (e.requested || e.ready) return;
    auto *imgs = glass::images();
    if (!imgs) return;
    e.requested = true;
    const std::string url = profile_art_url(id);
    e.ticket = imgs->request({url, 256, 256}, cache.life.weak(), [id](wnk::image::ImageResult r) {
        auto &c = art_cache();
        auto it = c.entries.find(id);
        if (it == c.entries.end()) return;
        it->second.ticket = 0;
        if (r.error != wnk::image::ImageError::None || !r.image || r.image->width <= 0 || r.image->height <= 0) {
            it->second.requested = false;
            return;
        }
        it->second.masked = mask_circle_rgba(*r.image);
        it->second.ready = true;
    });
}

// Circular 44px NAV GLASS badge button for Manage mode (delete dustbin or edit pencil).
class ManageBadgeButton : public View {
 public:
    ManageBadgeButton(std::string icon_light_name, std::string icon_dark_name, std::string label, ClickHandler on_click)
        : on_click_(std::move(on_click)) {
        set_focusable(true);
        set_focus_ring(false);
        set_width(Dim::fixed(kManageBadgeSize));
        set_height(Dim::fixed(kManageBadgeSize));
        accessible_label = std::move(label);
        icon_light_ = &add<IconView>(icon_url(icon_light_name));
        icon_dark_ = &add<IconView>(icon_url(icon_dark_name));
        icon_dark_->set_visible(false);
    }

 protected:
    wnk::Size measure_content(Ui &, wnk::Size) override { return {kManageBadgeSize, kManageBadgeSize}; }

    bool on_action(Ui &ui, const wnk::input::ActionEvent &e) override {
        if (e.action != wnk::input::Action::Confirm || !on_click_) return false;
        if (e.phase == wnk::input::Phase::Press) on_click_(ui);
        return true;
    }

    void update(Ui &ui, float dt) override {
        View::update(ui, dt);
        const bool focused = ui.is_focused(this);
        const float target = focused ? 1.0f : 0.0f;
        const float step = std::min(1.0f, dt / 0.18f);
        hover_t_ += (target - hover_t_) * step;
        if (focused != shown_dark_) {
            shown_dark_ = focused;
            icon_light_->set_visible(!focused);
            icon_dark_->set_visible(focused);
        }
    }

    void layout_content(Ui &ui, const wnk::Rect &c) override {
        const float icon_sz = c.h * 0.48f;
        const wnk::Rect r{c.x + (c.w - icon_sz) * 0.5f, c.y + (c.h - icon_sz) * 0.5f, icon_sz, icon_sz};
        icon_light_->layout(ui, r);
        icon_dark_->layout(ui, r);
    }

    void draw(Ui &ui) override {
        const wnk::Rect base = frame();
        const float s = 1.0f + 0.08f * hover_t_;
        const float nw = base.w * s, nh = base.h * s;
        const wnk::Rect f{base.x + (base.w - nw) * 0.5f, base.y + (base.h - nh) * 0.5f - 2.0f * hover_t_, nw, nh};
        const float rad = f.h * 0.5f;
        auto &r = ui.renderer();
        const float sh_a = 0.20f + 0.25f * hover_t_;
        r.fill_rect({f.x - 2, f.y + 3, f.w + 4, f.h + 4}, ui.fade(theme::Color::hex(0x000000FF).with_alpha(sh_a)),
                    rad + 2);
        if (ui.is_focused(this)) {
            r.fill_rect(f, ui.fade(theme::Color::hex(0xFFFFFFFF)), rad);
        } else {
            surface_.draw(ui, f, rad, glass::panel_style(), ui.alpha(), {}, glass::scroll_shift(*this));
        }
    }

 private:
    ClickHandler on_click_;
    IconView *icon_light_ = nullptr;
    IconView *icon_dark_ = nullptr;
    bool shown_dark_ = false;
    float hover_t_ = 0.0f;
    glass::Surface surface_;
};

}  // namespace

std::string profile_art_url(int art_id) {
    const int id = std::clamp(art_id, 1, profiles::kArtCount);
    return asset_url("profiles/art/art" + std::to_string(id) + ".jpg");
}

void preload_profile_art(int art_id) { ensure_art_requested(art_id); }

void release_profile_art_cache(int keep_art_id) {
    auto &c = art_cache();
    auto *imgs = glass::images();
    for (auto it = c.entries.begin(); it != c.entries.end();) {
        if (it->first == keep_art_id) {
            ++it;
            continue;
        }
        if (it->second.ticket != 0 && imgs) imgs->cancel(it->second.ticket);
        if (it->second.renderer != nullptr && it->second.tex != wnk::render::kNoTexture) {
            it->second.renderer->destroy_texture(it->second.tex);
        }
        it = c.entries.erase(it);
    }
}

void draw_avatar_disc(Ui &ui, const wnk::Rect &disc, profiles::AvatarType type, int art_id, int initials_color,
                      const std::string &initials, float font_size) {
    auto &r = ui.renderer();
    if (type == profiles::AvatarType::Art) {
        const int id = std::clamp(art_id, 1, profiles::kArtCount);
        ensure_art_requested(id);
        auto &e = art_cache().entries[id];
        if (e.ready && e.masked && e.tex == wnk::render::kNoTexture) {
            e.renderer = &r;
            e.tex = r.create_texture(e.masked->width, e.masked->height, e.masked->pixels.data());
            e.masked.reset();
        }
        if (e.tex != wnk::render::kNoTexture) {
            r.draw_image(e.tex, disc, ui.fade(theme::Color::hex(0xFFFFFFFF)));
            return;
        }
    }
    const float rad = disc.h * 0.5f;
    r.fill_rect(disc, ui.fade(theme::avatar_colour(initials_color)), rad);
    const wnk::render::TextStyle ts{ui.theme().bold, font_size, ui.fade(theme::kText)};
    const float tw = r.measure_text(ts, initials);
    r.draw_text(ts, {disc.x + (disc.w - tw) * 0.5f, disc.y + (disc.h - r.line_height(ts)) * 0.5f + r.ascent(ts)},
                initials);
}

ProfileAvatar::ProfileAvatar(std::string name, std::string initials, profiles::AvatarType avatar_type, int art_id,
                             int initials_color, ClickHandler on_click, float size)
    : name_(std::move(name)),
      initials_(std::move(initials)),
      avatar_type_(avatar_type),
      art_id_(art_id),
      initials_color_(initials_color),
      on_click_(std::move(on_click)),
      size_(size) {
    set_focusable(true);
    set_focus_ring(false);
    grow_.start(1, 1, 0, 0);
    glow_.set_lift(2.0f);
    glow_.set_expand(0.0f);
    glow_.set_shadow_alpha(0.75f);
    if (avatar_type_ == profiles::AvatarType::Art) ensure_art_requested(art_id_);
}

ProfileAvatar::ProfileAvatar(std::string name, ClickHandler on_add, float size)
    : is_add_(true),
      name_(std::move(name)),
      initials_("+"),
      on_click_(std::move(on_add)),
      size_(size) {
    set_focusable(true);
    set_focus_ring(false);
    grow_.start(1, 1, 0, 0);
    glow_.set_lift(2.0f);
    glow_.set_expand(0.0f);
    glow_.set_shadow_alpha(0.75f);
    plus_light_ = &add<IconView>(icon_url("plus"));
    plus_dark_ = &add<IconView>(icon_url("plus", true));
    plus_dark_->set_visible(false);
}

ProfileAvatar &ProfileAvatar::set_badge(Badge b) {
    if (b == badge_) return *this;
    badge_ = b;
    if (badge_icon_) remove_child(badge_icon_);
    badge_icon_ = nullptr;
    if (b != Badge::None && !managing_) {
        badge_icon_ = &add<IconView>(icon_url(b == Badge::Lock ? "lock" : "pencil"));
    }
    invalidate();
    return *this;
}

ProfileAvatar &ProfileAvatar::set_manage_actions(bool managing, ClickHandler on_delete, ClickHandler on_edit) {
    if (is_add_) return *this;
    managing_ = managing;
    if (delete_btn_) {
        remove_child(delete_btn_);
        delete_btn_ = nullptr;
    }
    if (edit_btn_) {
        remove_child(edit_btn_);
        edit_btn_ = nullptr;
    }
    if (managing_) {
        set_focusable(false);  // In manage mode the avatar itself is not an action; badges are focused.
        if (badge_icon_) {
            remove_child(badge_icon_);
            badge_icon_ = nullptr;
        }
        delete_btn_ = &add<ManageBadgeButton>("trash-red", "trash-red", "Delete " + name_, std::move(on_delete));
        edit_btn_ = &add<ManageBadgeButton>("pencil", "pencil-dark", "Edit " + name_, std::move(on_edit));
        delete_btn_->name = "profiles.delete." + name_;
        edit_btn_->name = "profiles.edit." + name_;
    } else {
        set_focusable(true);
    }
    invalidate();
    return *this;
}

ProfileAvatar &ProfileAvatar::set_current(bool on) {
    current_ = on;
    return *this;
}

ProfileAvatar &ProfileAvatar::set_name(std::string name) {
    name_ = std::move(name);
    return *this;
}

View *ProfileAvatar::edit_button() const { return edit_btn_; }
View *ProfileAvatar::delete_button() const { return delete_btn_; }

std::string ProfileAvatar::accessible_text() const {
    std::string t = name_;
    if (badge_ == Badge::Lock) t += ", locked";
    return t;
}

wnk::Size ProfileAvatar::measure_content(Ui &, wnk::Size) {
    return {size_ * kGrow + 36.0f, size_ * kGrow + kNameGap + kNameH + 16.0f};
}

bool ProfileAvatar::on_action(Ui &ui, const wnk::input::ActionEvent &e) {
    if (managing_ || e.action != wnk::input::Action::Confirm || !on_click_) return false;
    if (e.phase == wnk::input::Phase::Press) on_click_(ui);
    return true;
}

void ProfileAvatar::on_focus_changed(Ui &ui, bool focused) {
    View::on_focus_changed(ui, focused);
    grow_.start(grow_.value(ui.now_ms()), focused ? kGrow : 1.0f, ui.now_ms(), 200);
}

void ProfileAvatar::update(Ui &ui, float dt) {
    View::update(ui, dt);
    const bool focused = !managing_ && ui.is_focused(this);
    glow_.update(*this, dt, focused);
    const float target = focused ? 1.0f : 0.0f;
    lift_t_ += (target - lift_t_) * std::min(1.0f, dt / 0.20f);
    if (is_add_ && plus_light_ && plus_dark_) {
        plus_light_->set_visible(!focused);
        plus_dark_->set_visible(focused);
    }
}

void ProfileAvatar::layout_content(Ui &ui, const wnk::Rect &c) {
    const float s = grow_.value(ui.now_ms());
    const float cx = c.x + c.w * 0.5f, cy = c.y + size_ * kGrow * 0.5f;
    if (is_add_ && plus_light_ && plus_dark_) {
        const float icon_sz = size_ * 0.30f * s;
        const wnk::Rect pr{cx - icon_sz * 0.5f, cy - icon_sz * 0.5f - 2.0f * lift_t_, icon_sz, icon_sz};
        plus_light_->layout(ui, pr);
        plus_dark_->layout(ui, pr);
    }
    if (badge_icon_) {
        const float b = size_ * 0.24f;
        const float x = cx + size_ * s * 0.5f - b * 0.78f;
        const float y = cy + size_ * s * 0.5f - b * 0.78f;
        badge_icon_->layout(ui, {x + b * 0.22f, y + b * 0.22f, b * 0.56f, b * 0.56f});
    }
    if (managing_ && delete_btn_ && edit_btn_) {
        const float r_disc = size_ * 0.5f;
        const float offset = r_disc * 0.72f;
        const float half_b = kManageBadgeSize * 0.5f;
        // Superscript top-right: delete dustbin.
        delete_btn_->layout(ui, {cx + offset - half_b, cy - offset - half_b, kManageBadgeSize, kManageBadgeSize});
        // Subscript bottom-right: edit pencil.
        edit_btn_->layout(ui, {cx + offset - half_b, cy + offset - half_b, kManageBadgeSize, kManageBadgeSize});
    }
}

void ProfileAvatar::draw(Ui &ui) {
    auto &r = ui.renderer();
    const wnk::Rect f = frame();
    const bool focused = !managing_ && ui.is_focused(this);
    const float s = grow_.value(ui.now_ms());
    const float cx = f.x + f.w * 0.5f;
    const float cy = f.y + size_ * kGrow * 0.5f - 2.0f * lift_t_;
    const float d = size_ * s, rad = d * 0.5f;
    const wnk::Rect disc{cx - rad, cy - rad, d, d};

    if (is_add_) {
        const float sh_a = 0.16f + 0.16f * lift_t_;
        r.fill_rect({disc.x - 4, disc.y + 5, disc.w + 8, disc.h + 8},
                    ui.fade(theme::Color::hex(0x000000FF).with_alpha(sh_a)), rad + 4);
        if (focused) {
            r.fill_rect(disc, ui.fade(theme::Color::hex(0xFFFFFFFF)), rad);
        } else {
            glass_surface_.draw(ui, disc, rad, glass::panel_style(), ui.alpha(), {}, glass::scroll_shift(*this));
        }
    } else {
        glow_.draw_under(ui, disc, rad);
        draw_avatar_disc(ui, disc, avatar_type_, art_id_, initials_color_, initials_, size_ * 0.36f * s);
        glow_.draw_over(ui, disc, rad);
        if (focused) {
            r.stroke_rect({disc.x - 3, disc.y - 3, disc.w + 6, disc.h + 6}, ui.fade(theme::Color::hex(0xFFFFFFFF)),
                          3.0f, rad + 3);
        }
        if (badge_ != Badge::None && !managing_) {
            if (!grow_.done(ui.now_ms()) || s != laid_out_scale_) {
                laid_out_scale_ = s;
                invalidate();
            }
            const float b = size_ * 0.24f;
            const float bx = cx + d * 0.5f - b * 0.78f, by = cy + d * 0.5f - b * 0.78f;
            r.fill_rect({bx - 3, by - 3, b + 6, b + 6}, ui.fade(theme::kBackground), b * 0.5f + 3);
            r.fill_rect({bx, by, b, b}, ui.fade(theme::Color::hex(0x232836FF)), b * 0.5f);
        }
    }

    // Floating white text with subtle raised drop shadow (no hard border).
    const wnk::render::TextStyle ns_sh{ui.theme().bold, 30,
                                       ui.fade(theme::Color::hex(0x000000FF).with_alpha(0.55f))};
    const wnk::render::TextStyle ns{ui.theme().bold, 30,
                                    ui.fade(focused ? theme::Color::hex(0xFFFFFFFF) : theme::kText)};
    const float nw = std::min(r.measure_text(ns, name_), f.w);
    const float ny = f.y + size_ * kGrow + kNameGap;
    r.draw_text(ns_sh, {cx - nw * 0.5f, ny + r.ascent(ns) + 2.0f}, name_);
    r.draw_text(ns, {cx - nw * 0.5f, ny + r.ascent(ns)}, name_);
    if (current_) r.fill_rect({cx - 5, ny + kNameH, 10, 10}, ui.fade(theme::Color::hex(0xFFFFFFFF)), 5);
}

}  // namespace csweb::ui
