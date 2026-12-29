// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/screens/player_screen.hpp"

#include "core/guard.hpp"
#include "core/http_url.hpp"
#include "core/redact.hpp"
#include "player/link_priority.hpp"
#include "player/media_factory.hpp"
#include "settings/preferences.hpp"
#include "settings/proxy_rules.hpp"
#include "ui/theme/player_tokens.hpp"
#include "ui/theme/theme.hpp"
#include "ui/widgets/glass_dialog.hpp"
#include "ui/widgets/pill_button.hpp"
#include "ui/widgets/seek_bar.hpp"

#include "wnk/log.hpp"
#include "wnk/ui/forms.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <strings.h>

namespace csweb::ui {

using namespace wnk::ui;
using namespace wnk::media;
using wnk::input::Action;
using wnk::input::Phase;

namespace {

constexpr const char *kCat = "csweb";

std::string host_of(const std::string &url) {
    const size_t start = url.find("://");
    if (start == std::string::npos) return "?";
    const size_t end = url.find_first_of("/?#", start + 3);
    std::string host = url.substr(start + 3, end == std::string::npos ? std::string::npos : end - start - 3);
    if (const size_t at = host.rfind('@'); at != std::string::npos) host.erase(0, at + 1);
    return host;
}

std::string track_name(const TrackInfo &t) {
    std::string name = !t.title.empty() ? t.title : !t.language.empty() ? t.language : "Track " + std::to_string(t.index);
    if (!t.codec_label.empty()) name += " (" + t.codec_label + ")";
    return name;
}

std::string format_series_line(const app::PlayTarget &t) {
    if (t.season > 0 && t.episode > 0) {
        std::string s = "Season " + std::to_string(t.season) + " · Ep " + std::to_string(t.episode);
        if (!t.subtitle.empty()) {
            if (t.subtitle.rfind("S", 0) == 0 && t.subtitle.find("·") != std::string::npos) {
                const size_t pos = t.subtitle.find("E" + std::to_string(t.episode));
                if (pos != std::string::npos) {
                    size_t after = pos + 1 + std::to_string(t.episode).size();
                    while (after < t.subtitle.size() && (t.subtitle[after] == ' ' || t.subtitle[after] == ':')) ++after;
                    if (after < t.subtitle.size()) s += "  ·  " + t.subtitle.substr(after);
                    return s;
                }
            }
            s += "  ·  " + t.subtitle;
        }
        return s;
    }
    return t.subtitle;
}

}  // namespace

PlayerScreen::PlayerScreen(app::Services &s, app::PlayTarget target)
    : Screen(target.title), s_(s), target_(std::move(target)) {
    name = "player";

    // 1. Subtitles layer
    subs_view_ = &add<SubtitleView>();
    subs_view_->set_width(Dim::fill()).set_height(Dim::fill());
    subs_view_->set_provider([this]() -> SubtitleView::Cues {
        const int64_t at = position_us_ == kNoTime ? kNoTime : position_us_ - sub_delay_us_;
        if (external_sub_ >= 0) return player::cues_at(external_cues_, at);
        if (!controller_) return {};
        if (sub_delay_us_ == 0 || at == kNoTime) return controller_->subtitles_now();
        const int track = controller_->subtitle_track();
        return track < 0 ? SubtitleView::Cues{} : controller_->subtitle_store().active(track, at);
    });
    const long long size = s_.settings->get_int(settings::kSubtitleSize, 100);
    subs_view_->set_text_scale(0.055f * static_cast<float>(size > 0 && size <= 300 ? size : 100) / 100.0f);
    subs_view_->set_text_style(s_.settings->get_bool(settings::kSubtitleBox, false) ? SubtitleView::TextStyle::Box
                                                                                      : SubtitleView::TextStyle::Outline);

    // 2. Single shared backdrop frost scrim (for episode sidebar)
    shared_scrim_ = &add<View>();
    shared_scrim_->set_width(Dim::fill()).set_height(Dim::fill());
    shared_scrim_->set_background(player_tokens::kSharedScrim);
    shared_scrim_->set_opacity(0.0f);
    shared_scrim_->set_visible(false);

    // 3. Center seek feedback animation (shown only when controls are hidden)
    seek_feedback_ = &add<SeekFeedbackOverlay>();

    // 4. Main HUD overlay (dark gradient scrims + top-left + center + bottom)
    hud_ = &add<View>();
    hud_->set_width(Dim::fill()).set_height(Dim::fill());
    hud_->set_visible(false);

    // 4a. Subtle top (25%) and bottom (40%) dark gradient scrims
    dark_scrims_ = &hud_->add<PlayerScrimOverlay>();

    // 4b. Top-left floating icons (no backgrounds; label reveals on hover/focus)
    top_left_row_ = &hud_->add<wnk::ui::Row>(24);
    top_left_row_->set_align(Align::Start, Align::Start);
    top_left_row_->set_padding({player_tokens::kSafeX, player_tokens::kSafeTop, 0, 0});
    top_left_row_->set_focus_scope(false, true);

    back_btn_ = &top_left_row_->add<PlayerIconButton>(
        "back", "Back", PlayerIconButton::Mode::Floating,
        [this](Ui &ui) {
            save_position();
            stop_playback();
            s_.router->back(ui);
        },
        static_cast<int>(std::round(player_tokens::kTopIconSize * 1.2f)), true);
    back_btn_->name = "player.back";

    restart_btn_ = &top_left_row_->add<PlayerIconButton>(
        "replay", "Play from beginning", PlayerIconButton::Mode::Floating,
        [this](Ui &ui) {
            if (controller_) controller_->seek(0);
            show_controls(false);
            (void)ui;
        },
        static_cast<int>(std::round(player_tokens::kTopIconSize * 1.2f)), true);
    restart_btn_->name = "player.restart";

    // 4c. Center controls: [-10s] [PLAY/PAUSE] [+10s]
    center_row_ = &hud_->add<wnk::ui::Row>(52);
    center_row_->set_align(Align::Center, Align::Center);
    center_row_->set_focus_scope(false, true);

    const int init_sec = seek_seconds(false);
    center_rew_ = &center_row_->add<SpiralSkipButton>(
        false, init_sec, [this](Ui &ui) { trigger_skip(ui, false, false); }, player_tokens::kCenterSpiralSize);
    center_rew_->name = "player.center.rew";

    center_play_ = &center_row_->add<PlayerIconButton>(
        "pause", "Pause", PlayerIconButton::Mode::Frosted,
        [this](Ui &) {
            if (controller_) controller_->toggle_pause();
            show_controls(false);
        },
        player_tokens::kCenterPlaySize, true);
    center_play_->name = "player.pause";

    center_fwd_ = &center_row_->add<SpiralSkipButton>(
        true, init_sec, [this](Ui &ui) { trigger_skip(ui, true, false); }, player_tokens::kCenterSpiralSize);
    center_fwd_->name = "player.center.fwd";

    // 4d. Bottom HUD stack (Title block + Timeline pill + Bottom button groups)
    bottom_area_ = &hud_->add<Column>(18);
    bottom_area_->set_align(Align::Stretch, Align::End);
    bottom_area_->set_padding({player_tokens::kSafeX, 0, player_tokens::kSafeX, player_tokens::kSafeBottom});

    title_block_ = &bottom_area_->add<Column>(4);
    auto &title_row = title_block_->add<wnk::ui::Row>(16);
    title_ = &title_row.add<Label>(target_.title, TextRole::Title);
    title_->set_font_size(player_tokens::kTitleSize).set_bold(true).set_color(player_tokens::kWhite);
    bar_badge_row_ = &title_row.add<wnk::ui::Row>(8);
    bar_badge_row_->set_align(Align::Start, Align::Center);

    const std::string sline = format_series_line(target_);
    series_line_ = &title_block_->add<Label>(sline);
    series_line_->set_font_size(player_tokens::kSubtitleSize).set_color(player_tokens::kWhiteSoft);
    series_line_->set_visible(!sline.empty());

    auto &meta_row = title_block_->add<wnk::ui::Row>(16);
    source_ = &meta_row.add<Label>("", TextRole::Small);
    source_->set_color(player_tokens::kWhiteMuted);
    torrent_info_ = &meta_row.add<Label>("", TextRole::Small);
    torrent_info_->set_color(player_tokens::kWhiteSoft);
    torrent_info_->set_visible(false);

    // Timeline pill
    timeline_ = &bottom_area_->add<TimelinePill>(
        [this](Ui &, int64_t at) {
            if (controller_) controller_->seek(at);
        },
        [this](Ui &) { show_controls(false); },
        [this]() {
            show_remaining_ = !show_remaining_;
            show_controls(false);
        });
    timeline_->name = "player.timeline";

    // Bottom button row: left group [-10, Play/Pause, +10] + spacer + right group [Fit, Episodes, Sources, Subtitles, Audio]
    buttons_row_ = &bottom_area_->add<wnk::ui::Row>(16);
    buttons_row_->set_align(Align::Stretch, Align::Center);
    buttons_row_->set_focus_scope(false, true);

    bot_rew_ = &buttons_row_->add<SpiralSkipButton>(
        false, init_sec, [this](Ui &ui) { trigger_skip(ui, false, false); }, player_tokens::kBottomSpiralSize);
    bot_rew_->name = "player.bot.rew";

    bot_play_ = &buttons_row_->add<PlayerIconButton>(
        "pause", "Pause", PlayerIconButton::Mode::Frosted,
        [this](Ui &) {
            if (controller_) controller_->toggle_pause();
            show_controls(false);
        },
        player_tokens::kBottomBtnSize, true);
    bot_play_->name = "player.bot.pause";

    bot_fwd_ = &buttons_row_->add<SpiralSkipButton>(
        true, init_sec, [this](Ui &ui) { trigger_skip(ui, true, false); }, player_tokens::kBottomSpiralSize);
    bot_fwd_->name = "player.bot.fwd";

    auto &btn_spacer = buttons_row_->add<View>();
    btn_spacer.set_width(Dim::fill());

    // Right group exact order: Fit/Original, Episode List (series only), Sources, Subtitles, Audio
    aspect_btn_ = &buttons_row_->add<PlayerIconButton>(
        "aspect", "Fit to screen", PlayerIconButton::Mode::Frosted,
        [this](Ui &) {
            toggle_aspect_mode();
            show_controls(false);
        },
        player_tokens::kBottomBtnSize, true);
    aspect_btn_->name = "player.aspect";
    aspect_btn_->set_visible(false);

    episodes_btn_ = &buttons_row_->add<PlayerIconButton>(
        "list", "Episode List", PlayerIconButton::Mode::Frosted,
        [this](Ui &ui) { open_episodes(ui); }, player_tokens::kBottomBtnSize, true);
    episodes_btn_->name = "player.episodes";
    episodes_btn_->set_visible(target_.episodes.size() > 1);

    sources_btn_ = &buttons_row_->add<PlayerIconButton>(
        "server", "Sources", PlayerIconButton::Mode::Frosted,
        [this](Ui &ui) { open_sources(ui); }, player_tokens::kBottomBtnSize, true);
    sources_btn_->name = "player.sources";
    sources_btn_->set_visible(false);

    subtitles_btn_ = &buttons_row_->add<PlayerIconButton>(
        "subtitles", "Subtitles", PlayerIconButton::Mode::Frosted,
        [this](Ui &ui) { open_subtitles(ui); }, player_tokens::kBottomBtnSize, true);
    subtitles_btn_->name = "player.subtitles";
    subtitles_btn_->set_visible(false);

    audio_btn_ = &buttons_row_->add<PlayerIconButton>(
        "waveform", "Audio", PlayerIconButton::Mode::Frosted,
        [this](Ui &ui) { open_audio(ui); }, player_tokens::kBottomBtnSize, true);
    audio_btn_->name = "player.audio";
    audio_btn_->set_visible(false);

    // 5. Skip Intro / Next Episode pills layer (shows even when HUD is hidden)
    auto &pills = add<wnk::ui::Row>(16);
    pills_layer_ = &pills;
    pills.set_width(Dim::fill());
    pills.set_align(Align::Stretch, Align::End);
    pills.set_padding({player_tokens::kSafeX, 0, player_tokens::kSafeX,
                       player_tokens::kSafeBottom + player_tokens::kTimelinePillH + player_tokens::kBottomBtnSize + 52.0f});

    skip_intro_pill_ = &pills.add<CountdownPillButton>("Skip Intro", player_tokens::kAutoAdvanceSec, [this](Ui &) {
        if (controller_ && intro_end_us_ > 0) {
            controller_->seek(intro_end_us_);
        }
        skip_intro_pill_->cancel();
    });
    skip_intro_pill_->name = "player.skip_intro";
    skip_intro_pill_->set_visible(false);

    auto &pills_spacer = pills.add<View>();
    pills_spacer.set_width(Dim::fill());

    next_ep_pill_ = &pills.add<CountdownPillButton>("Next Episode", player_tokens::kAutoAdvanceSec, [this](Ui &ui) {
        play_next(ui);
    });
    next_ep_pill_->name = "player.next";
    next_ep_pill_->set_visible(false);
    pills_layer_->set_visible(false);

    // 6. Right-side Episode List Sidebar
    episode_sidebar_ = &add<EpisodeSidebar>(
        [this](Ui &ui, size_t index) {
            scrim_alpha_.target = 0.0f;
            if (index != target_.index) play_episode(ui, index);
            else show_controls(true);
        },
        [this](Ui &ui) {
            scrim_alpha_.target = 0.0f;
            show_controls(true);
            (void)ui;
        });
    episode_sidebar_->set_align(Align::End, Align::Stretch);
    episode_sidebar_->set_padding({0, player_tokens::kSafeTop, 28.0f, player_tokens::kSafeBottom});
    if (target_.episodes.size() > 1) {
        episode_sidebar_->populate(target_.episodes, target_.index, [this](const library::EpisodeRef &e) {
            const auto p = s_.library->get().view_pos(target_.provider, e.data);
            return (p && p->duration_ms > 0) ? static_cast<int>(library::visual_progress(*p) * 100) : 0;
        });
    }

    // 7. Frosted center loading/buffering spinner (no background container, replaces center buttons while busy)
    spinner_ = &add<FrostedSpinner>(92.0f);
    spinner_->set_align(Align::Center, Align::Center);
    spinner_->set_visible(true);

    // 8. Inline "Skip loading (N)" pill + status/error message below the centered spinner
    skip_box_ = &add<Column>(10);
    skip_box_->set_align(Align::Center, Align::Center);
    skip_box_->set_padding({0, 220, 0, 0});
    skip_ = &skip_box_->add<PillButton>("Skip loading", "skip", PillButton::Style::Glass,
                                        [this](Ui &ui) { start_best(ui); }, 58);
    skip_->set_frosted(true);
    skip_->name = "player.skip";
    skip_->set_visible(false);
    skip_caption_ = &skip_box_->add<Label>("", TextRole::Small);
    skip_caption_->set_color(player_tokens::kWhiteMuted);
    skip_caption_->set_align(Align::Center, Align::Start);
    skip_caption_->set_visible(false);
    loading_text_ = &skip_box_->add<Label>("", TextRole::Body);
    loading_text_->set_color(player_tokens::kWhiteSoft).set_max_lines(3);
    loading_text_->set_align(Align::Center, Align::Start);
    loading_text_->set_visible(false);

    // While loading links before playback starts, show only Back + Title block in HUD
    restart_btn_->set_visible(false);
    center_row_->set_visible(false);
    timeline_->set_visible(false);
    buttons_row_->set_visible(false);
    hud_->set_visible(true);
    hud_alpha_.value = 1.0f;
    hud_alpha_.target = 1.0f;
}

PlayerScreen::~PlayerScreen() {
    if (request_ != 0) s_.runtime->cancel(request_);
    save_position();
    stop_playback();
}

void PlayerScreen::on_show(Ui &ui) {
    Screen::on_show(ui);
    if (request_ == 0 && links_.empty() && loading_) load_links();
    if (controller_) ui.set_clear_color(wnk::render::kTransparent);
}

void PlayerScreen::on_hide(Ui &ui) {
    ui.set_clear_color(std::nullopt);
    Screen::on_hide(ui);
}

bool PlayerScreen::on_back(Ui &ui) {
    // Task 11 exact Back-key order:
    // 1. Scrub in progress -> cancel scrub, snap thumb & time back
    if (timeline_ && timeline_->seek_bar().scrubbing()) {
        timeline_->seek_bar().cancel_scrub();
        show_controls(false);
        return true;
    }
    // 2. Skip Intro / Next Episode pill showing -> cancel auto-countdown
    if (skip_intro_pill_ && skip_intro_pill_->visible() && skip_intro_pill_->active()) {
        skip_intro_pill_->cancel();
        return true;
    }
    if (next_ep_pill_ && next_ep_pill_->visible() && next_ep_pill_->active()) {
        next_ep_pill_->cancel();
        return true;
    }
    // 3. Episode sidebar open -> close it and reset focus to Play/Pause
    if (episode_sidebar_ && episode_sidebar_->is_open()) {
        episode_sidebar_->close();
        scrim_alpha_.target = 0.0f;
        show_controls(true);
        return true;
    }
    // 4. Controls visible -> hide controls only (never exit player from visible controls)
    if (controller_ && hud_alpha_.value > 0.5f) {
        hide_controls(ui);
        return true;
    }
    // 5. Controls hidden -> exit player
    save_position();
    stop_playback();
    return false;
}

namespace {
const char *const kTrailerFallbackHosts[] = {
    "https://pipedapi.kavin.rocks",
    "https://pipedapi.adminforge.de",
    "https://inv.nadeko.net",
    "https://iv.datura.network",
};

bool is_direct_video_url(const std::string &u) {
    auto ci_find = [&](const char *needle) {
        std::string low = u;
        for (char &c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return low.find(needle) != std::string::npos;
    };
    return ci_find(".mp4") || ci_find(".m3u8") || ci_find(".webm") || ci_find(".mkv");
}

std::string extract_youtube_id(const std::string &u) {
    auto pos = u.find("youtu.be/");
    if (pos != std::string::npos) {
        std::string id = u.substr(pos + 9);
        auto end = id.find_first_of("?&#/");
        return end == std::string::npos ? id : id.substr(0, end);
    }
    pos = u.find("v=");
    if (pos != std::string::npos && (u.find("youtube.com") != std::string::npos || u.find("youtube-nocookie.com") != std::string::npos)) {
        std::string id = u.substr(pos + 2);
        auto end = id.find_first_of("&#/");
        return end == std::string::npos ? id : id.substr(0, end);
    }
    pos = u.find("/embed/");
    if (pos != std::string::npos) {
        std::string id = u.substr(pos + 7);
        auto end = id.find_first_of("?&#/");
        return end == std::string::npos ? id : id.substr(0, end);
    }
    return {};
}
}  // namespace

void PlayerScreen::load_links() {
    if (target_.is_trailer && is_direct_video_url(target_.data)) {
        runtime::Link l;
        l.name = "Trailer";
        l.source = target_.provider;
        l.url = target_.data;
        l.link_type = (target_.data.find(".m3u8") != std::string::npos) ? "M3U8" : "VIDEO";
        l.quality = 720;
        links_.push_back(std::move(l));
        loading_ = false;
        if (Ui *u = this->ui()) start_best(*u);
        return;
    }
    loading_ = true;
    request_ = s_.runtime->request(
        {{"op", "links"}, {"provider", target_.provider}, {"url", target_.data}, {"withHeaders", true}},
        core::guarded(life_.weak(), [this](const nlohmann::json &e) {
            const std::string ev = e.value("event", "");
            if (ev == "link") {
                runtime::Link nl = runtime::parse_link(e);
                const std::string cu = core::canonical_http_url(nl.url);
                const bool dup = !cu.empty() && std::any_of(links_.begin(), links_.end(), [&](const runtime::Link &x) {
                    return core::canonical_http_url(x.url) == cu;
                });
                if (dup) return;
                links_.push_back(std::move(nl));
                const auto &l = links_.back();
                WNK_LOGD(kCat, "link: %s %s %s from %s", l.name.c_str(), runtime::quality_label(l.quality).c_str(),
                         l.link_type.c_str(), host_of(l.url).c_str());
                links_changed();
            } else if (ev == "subtitle") {
                subtitles_.push_back(runtime::parse_subtitle(e));
                update_right_buttons_visibility();
            }
        }),
        core::guarded(life_.weak(), [this](bool ok, const std::string &error) {
            request_ = 0;
            loading_ = false;
            if (!ok) load_error_ = error;
            WNK_LOGI(kCat, "links loaded: %zu links, %zu subtitles%s%s", links_.size(), subtitles_.size(),
                     ok ? "" : ", error: ", error.c_str());
            if (Ui *u = this->ui()) {
                if (!started_) {
                    bool any_playable = false;
                    for (const auto &l : links_) {
                        if (player::playable(l)) {
                            any_playable = true;
                            break;
                        }
                    }
                    if (!any_playable && target_.is_trailer) {
                        const std::string yt = extract_youtube_id(target_.data);
                        if (!yt.empty()) {
                            loading_ = true;
                            try_youtube_trailer_fallback(yt, 0);
                            return;
                        }
                        no_links("Trailer unavailable", false);
                        return;
                    }
                    if (!ok && !error.empty() && error != "Cancelled") u->toast(error, 4000);
                    start_best(*u);
                }
            }
        }));
}

void PlayerScreen::try_youtube_trailer_fallback(const std::string &yt_id, size_t instance_idx) {
    constexpr size_t n_hosts = sizeof(kTrailerFallbackHosts) / sizeof(kTrailerFallbackHosts[0]);
    if (instance_idx >= n_hosts) {
        loading_ = false;
        no_links("Trailer unavailable", false);
        return;
    }
    const std::string base = kTrailerFallbackHosts[instance_idx];
    const bool is_piped = (base.find("piped") != std::string::npos);
    const std::string api_url = is_piped ? (base + "/streams/" + yt_id) : (base + "/api/v1/videos/" + yt_id);
    WNK_LOGI(kCat, "trailer fallback [%zu] %s", instance_idx, api_url.c_str());
    wnk::net::HttpRequest req;
    req.url = api_url;
    req.timeout_ms = 6000;
    auto http = s_.ctx->http();
    wnk::async::run_then_post<wnk::net::HttpResponse>(
        s_.ctx->pool(), s_.ctx->dispatcher(), life_.weak(), {},
        [http, req](const wnk::async::CancellationToken &tok) { return http->perform(req, tok); },
        [this, yt_id, instance_idx, is_piped](wnk::net::HttpResponse res) {
        if (res.status >= 200 && res.status < 300 && !res.body.empty()) {
            try {
                const auto j = nlohmann::json::parse(res.body);
                std::string stream_url;
                std::string ltype = "VIDEO";
                int qual = 720;
                if (is_piped) {
                    if (j.contains("hls") && j["hls"].is_string() && !j["hls"].get<std::string>().empty()) {
                        stream_url = j["hls"].get<std::string>();
                        ltype = "M3U8";
                    } else if (j.contains("videoStreams") && j["videoStreams"].is_array()) {
                        for (const auto &vs : j["videoStreams"]) {
                            if (vs.value("videoOnly", true)) continue;
                            const std::string u = vs.value("url", "");
                            if (!u.empty()) {
                                stream_url = u;
                                break;
                            }
                        }
                    }
                } else {
                    if (j.contains("formatStreams") && j["formatStreams"].is_array()) {
                        for (const auto &fs : j["formatStreams"]) {
                            const std::string u = fs.value("url", "");
                            if (!u.empty()) {
                                stream_url = u;
                                break;
                            }
                        }
                    }
                }
                if (!stream_url.empty()) {
                    runtime::Link l;
                    l.name = "Trailer";
                    l.source = is_piped ? "Piped" : "Invidious";
                    l.url = std::move(stream_url);
                    l.link_type = ltype;
                    l.quality = qual;
                    links_.push_back(std::move(l));
                    loading_ = false;
                    if (Ui *u = this->ui()) start_best(*u);
                    return;
                }
            } catch (...) {}
        }
        try_youtube_trailer_fallback(yt_id, instance_idx + 1);
    });
}

void PlayerScreen::links_changed() {
    size_t usable = 0;
    bool auto_skip = false;
    const auto prefs = link_preferences();
    for (const auto &l : links_) {
        if (!player::playable(l)) continue;
        ++usable;
        if (player::link_priority(l, prefs) >= player::kAutoSkipPriority) auto_skip = true;
    }
    update_right_buttons_visibility();
    if (!started_ && usable > 0) {
        const bool was_hidden = !skip_->visible();
        skip_->set_text("Skip loading (" + std::to_string(usable) + ")");
        skip_->set_visible(true);
        skip_caption_->set_text(std::to_string(usable) + (usable == 1 ? " link loaded" : " links loaded"));
        skip_caption_->set_visible(true);
        if (was_hidden) {
            if (Ui *u = this->ui()) u->focus(skip_);
        }
    }
    if (!started_ && auto_skip) {
        if (Ui *u = this->ui()) start_best(*u);
    }
}

void PlayerScreen::start_best(Ui &ui) {
    if (started_) return;
    const double now = ui.now_ms();
    for (size_t i : player::sort_links(links_, link_preferences())) {
        if (!player::playable(links_[i]) || errored_.count(i)) continue;
        const std::string cu = core::canonical_http_url(links_[i].url);
        if (!cu.empty() && errored_urls_.count(cu)) continue;
        const std::string h = host_of(links_[i].url);
        if (!h.empty() && host_cooldown_until_ms_.count(h) && host_cooldown_until_ms_[h] > now) continue;
        started_ = true;
        play_link(ui, i);
        return;
    }
    if (!loading_) no_links(links_.empty() ? "No links found" : "No playable links found");
}

void PlayerScreen::no_links(const std::string &why, bool link_hints) {
    stop_playback();
    spinner_->set_visible(false);
    skip_->set_visible(false);
    skip_caption_->set_visible(false);
    skip_box_->set_visible(true);
    loading_text_->set_visible(true);
    if (!link_hints) {
        loading_text_->set_text(why + ".");
    } else {
        loading_text_->set_text(why + (load_error_.empty() ? std::string() : " (" + load_error_ + ")") + ".");
    }
    if (Ui *u = this->ui()) {
        u->set_clear_color(std::nullopt);
        if (center_play_ && center_row_ && center_row_->visible()) u->focus(center_play_);
        else if (back_btn_) u->focus(back_btn_);
    }
}

void PlayerScreen::stop_playback() {
    torrent_cancel_.cancel();
    proxy_cancel_.cancel();
    if (controller_) {
        controller_->stop();
        controller_.reset();
    }
    if (screen_on_.held()) screen_on_.release();
    if (seek_feedback_) seek_feedback_->clear();
    playback_start_ms_ = 0;
    detected_quality_ = {};
    stream_w_ = stream_h_ = 0;
}

void PlayerScreen::play_link(Ui &ui, size_t index) {
    if (index >= links_.size()) return;
    stop_playback();
    if (last_good_position_us_ < 0 && !target_.is_trailer && s_.library) {
        const int64_t start = s_.library->get().start_position_ms(target_.provider, target_.data);
        if (start > 0) last_good_position_us_ = start * 1000;
    }
    if (index != proxy_retry_index_) {
        proxy_retry_index_ = index;
        proxy_retries_ = 0;
    }
    current_ = index;
    playback_start_ms_ = 0;
    populate_quality_badges(links_[index], nullptr);
    if (player::is_torrent(links_[index])) {
        begin_torrent(ui, index);
        return;
    }
    start_link(ui, links_[index]);
}

void PlayerScreen::begin_torrent(Ui &ui, size_t index) {
    const runtime::Link &link = links_[index];
    WNK_LOGI(kCat, "playing link %zu: %s (torrent)", index, link.name.c_str());
    spinner_->set_visible(true);
    skip_->set_visible(false);
    skip_caption_->set_visible(false);
    loading_text_->set_visible(true);
    loading_text_->set_text("Starting the torrent…");
    hud_->set_visible(true);
    source_->set_text(link_label(link));
    if (!s_.torrent) {
        errored_.insert(index);
        ui.toast("Torrents cannot be played here.", 3500);
        next_mirror(ui);
        return;
    }
    torrent_cancel_.cancel();
    torrent_cancel_ = wnk::async::CancellationSource();
    s_.torrent->resolve(
        link.url, torrent_cancel_.token(), life_.weak(),
        [this, index](const torrent::Progress &p) {
            if (current_ != index) return;
            loading_text_->set_text("Starting the torrent… " + torrent::status_text(p));
        },
        [this, index](const torrent::Resolved &r) {
            Ui *u = this->ui();
            if (current_ != index || !u) return;
            if (!r.ok) {
                WNK_LOGW(kCat, "torrent link %zu failed: %s", index, r.error.c_str());
                errored_.insert(index);
                u->toast("This torrent failed: " + r.error, 3500);
                next_mirror(*u);
                return;
            }
            runtime::Link local = links_[index];
            local.url = r.url;
            local.link_type = "VIDEO";
            local.referer.clear();
            local.headers.clear();
            start_link(*u, local);
            torrent_hash_ = r.hash;
            torrent_polled_ms_ = 0;
        });
}

settings::ProxyRule PlayerScreen::proxy_rule(const runtime::Link &link) const {
    if (link.url.rfind("http://127.0.0.1", 0) == 0) return {};
    return settings::proxy_rule_for(*s_.settings, target_.provider);
}

void PlayerScreen::start_link(Ui &ui, runtime::Link link) {
    const settings::ProxyRule rule = proxy_rule(link);
    if (rule.type == settings::ProxyRule::Type::Personal) {
        open_link(ui, link, rule.url, {});
        return;
    }
    if (rule.type != settings::ProxyRule::Type::Free || !s_.proxy) {
        open_link(ui, link, {}, {});
        return;
    }
    const std::string country = rule.country;
    const std::string ready = s_.proxy->current(country);
    if (!ready.empty()) {
        open_link(ui, link, ready, country);
        return;
    }
    spinner_->set_visible(true);
    skip_->set_visible(false);
    skip_caption_->set_visible(false);
    loading_text_->set_visible(true);
    loading_text_->set_text("Finding a proxy…");
    hud_->set_visible(true);
    source_->set_text(link_label(link));
    proxy_cancel_.cancel();
    proxy_cancel_ = wnk::async::CancellationSource();
    const size_t index = current_;
    s_.proxy->acquire(
        country, proxy_cancel_.token(), life_.weak(),
        [this, index](const std::string &status) {
            if (current_ == index) loading_text_->set_text(status);
        },
        [this, index, link, country](const std::string &proxy, const std::string &error) {
            Ui *u = this->ui();
            if (current_ != index || !u) return;
            if (proxy.empty()) {
                WNK_LOGW(kCat, "proxy: %s", error.c_str());
                errored_.insert(index);
                u->toast("No working proxy: " + error, 4000);
                next_mirror(*u);
                return;
            }
            open_link(*u, link, proxy, country);
        });
}

void PlayerScreen::open_link(Ui &ui, runtime::Link link, const std::string &proxy, const std::string &country) {
    link.url = core::canonical_http_url(link.url);
    if (!link.referer.empty()) link.referer = core::canonical_http_url(link.referer);
    for (auto &a : link.audio_tracks) {
        if (!a.url.empty()) a.url = core::canonical_http_url(a.url);
    }
    proxy_in_use_ = proxy;
    proxy_country_ = country;
    torrent_hash_.clear();
    torrent_info_->set_visible(false);
    link_open_ms_ = ui.now_ms();
    WNK_LOGI(kCat, "playing link %zu: %s %s (%s)", current_, link.name.c_str(), runtime::quality_label(link.quality).c_str(),
             player::is_adaptive(link) ? "adaptive" : "ffmpeg");
    tracks_.clear();
    skip_->set_visible(false);
    skip_caption_->set_visible(false);
    loading_text_->set_visible(false);
    skip_box_->set_visible(false);
    restart_btn_->set_visible(true);
    timeline_->set_visible(true);
    buttons_row_->set_visible(true);
    center_row_->set_visible(true);
    hud_->set_visible(true);
    hud_alpha_.value = 1.0f;
    hud_alpha_.target = 1.0f;
    was_controls_visible_ = true;
    if (center_play_) ui.focus(center_play_);
    source_->set_text(link_label(link));
    ui.set_clear_color(wnk::render::kTransparent);
    std::shared_ptr<wnk::net::HttpTransport> http = s_.player_http ? s_.player_http : s_.ctx->http();
    if (!proxy.empty()) {
        WNK_LOGI(kCat, "link %zu through %s proxy %s", current_, country.empty() ? "a personal" : country.c_str(),
                 net::proxy_label(proxy).c_str());
        http = std::make_shared<net::ProxiedTransport>(http, proxy);
    }
    controller_ = std::make_unique<PlaybackController>(player::make_source(link, http, s_.device,
                                                                           settings::preferred_max_height(*s_.settings)),
                                                       player::make_backend(s_.device),
                                                       s_.ctx->dispatcher(), PlaybackOptions{});
    controller_->set_state_callback(core::guarded(life_.weak(), [this](PlayState from, PlayState to, const PlaybackSnapshot &snap) {
        const std::string error = core::redact_queries(snap.error);
        WNK_LOGI(kCat, "player %s -> %s%s%s", play_state_name(from), play_state_name(to), error.empty() ? "" : ": ",
                 error.c_str());
        if (to == PlayState::Ready) {
            if (playback_start_ms_ == 0 && this->ui()) playback_start_ms_ = this->ui()->now_ms();
            if (current_ < links_.size()) populate_quality_badges(links_[current_], &snap);
            apply_aspect_mode(aspect_mode_);
            if (pending_seek_us_ > 0) {
                const int64_t tgt = (snap.duration_us > 0) ? std::min(pending_seek_us_, snap.duration_us) : pending_seek_us_;
                WNK_LOGI(kCat, "player: source switch seeking to %lld s", static_cast<long long>(tgt / 1000000));
                controller_->seek(tgt);
                if (pending_was_paused_) controller_->pause();
                // Keep pending_seek_us_ intact until playback actually settles past the seek, so an
                // immediate error/interrupt after Ready does not lose the resume position.
                pending_was_paused_ = false;
                resumed_ = true;
            } else if (!resumed_) {
                resumed_ = true;
                const int64_t start = last_good_position_us_ > 0
                                          ? last_good_position_us_
                                          : s_.library->get().start_position_ms(target_.provider, target_.data) * 1000;
                if (start > 0) {
                    last_good_position_us_ = start;
                    pending_seek_us_ = start;
                    WNK_LOGI(kCat, "player: resuming at %lld s", static_cast<long long>(start / 1000000));
                    controller_->seek(start);
                }
            }
            tracks_ = snap.info.tracks;
            update_right_buttons_visibility();
            if (external_sub_ < 0) {
                for (const TrackInfo &t : tracks_) {
                    if (t.type == TrackType::Subtitle && t.subtitle != SubtitleKind::None && t.is_default) {
                        controller_->set_subtitle_track(t.index);
                        break;
                    }
                }
            }
            auto_select_subtitles();
            auto_select_audio();
        } else if (to == PlayState::Ended) {
            ended_pending_ = true;
        } else if (to == PlayState::Paused) {
            save_position();
        } else if (to == PlayState::Error && player::decoder_still_held(snap.error)) {
            held_pending_ = true;
        } else if (to == PlayState::Error && !proxy_in_use_.empty() && !proxy_country_.empty() &&
                   proxy_retries_ < kMaxProxyRetries && playback_start_ms_ == 0) {
            s_.proxy->mark_bad(proxy_country_, proxy_in_use_);
            proxy_retries_++;
            retry_pending_ = true;
            if (Ui *u = this->ui()) u->toast("Proxy failed; trying another (" + std::to_string(proxy_retries_) + ")", 2500);
        } else if (to == PlayState::Error) {
            errored_.insert(current_);
            if (current_ < links_.size()) {
                const std::string cu = core::canonical_http_url(links_[current_].url);
                if (!cu.empty()) errored_urls_.insert(cu);
                const std::string h = host_of(links_[current_].url);
                if (!h.empty()) {
                    if (error.find("429") != std::string::npos) {
                        const double now = this->ui() ? this->ui()->now_ms() : 0.0;
                        host_cooldown_until_ms_[h] = now + 30000.0;
                        WNK_LOGW(kCat, "player: host %s rate-limited (429); cooling down 30s", h.c_str());
                    } else if (error.find("403") != std::string::npos) {
                        host_failures_[h]++;
                        WNK_LOGW(kCat, "player: host %s returned 403 (failures=%d)", h.c_str(), host_failures_[h]);
                    }
                }
            }
            if (pending_seek_us_ <= 0) {
                if (position_us_ > 0 && playback_start_ms_ > 0) pending_seek_us_ = position_us_;
                else if (last_good_position_us_ > 0) pending_seek_us_ = last_good_position_us_;
            }
            next_pending_ = true;
            const std::string why = error.empty() ? std::string("playback error") : error;
            const bool personal = !proxy_in_use_.empty() && proxy_country_.empty();
            if (Ui *u = this->ui()) {
                u->toast((personal ? "Proxy link failed: " : "Trying another source… (") + why +
                             (personal ? "" : ")"),
                         3500);
            }
        }
    }));
    apply_aspect_mode(aspect_mode_);
    controller_->open(link.url);
    update_right_buttons_visibility();
    show_controls(true);
}

void PlayerScreen::poll_torrent(Ui &ui) {
    if (torrent_hash_.empty() || !s_.torrent || torrent_polling_ || !hud_->visible()) return;
    if (torrent_polled_ms_ != 0 && ui.now_ms() - torrent_polled_ms_ < 2000) return;
    torrent_polled_ms_ = ui.now_ms();
    torrent_polling_ = true;
    const std::string hash = torrent_hash_;
    s_.torrent->status(hash, life_.weak(), [this, hash](bool ok, const torrent::Progress &p) {
        torrent_polling_ = false;
        if (hash != torrent_hash_) return;
        torrent_info_->set_text(ok ? torrent::status_text(p) + "   " : std::string());
        torrent_info_->set_visible(ok);
    });
}

void PlayerScreen::next_mirror(Ui &ui) {
    const auto order = player::sort_links(links_, link_preferences());
    const double now = ui.now_ms();
    auto it = std::find(order.begin(), order.end(), current_);
    auto start = (it == order.end()) ? order.begin() : std::next(it);
    // First pass: prefer links whose host has not returned 403/429 in this session.
    for (auto pass = 0; pass < 2; ++pass) {
        for (auto cur = start; cur < order.end(); ++cur) {
            const size_t idx = *cur;
            if (!player::playable(links_[idx]) || errored_.count(idx)) continue;
            const std::string cu = core::canonical_http_url(links_[idx].url);
            if (!cu.empty() && errored_urls_.count(cu)) continue;
            const std::string h = host_of(links_[idx].url);
            if (pass == 0 && !h.empty()) {
                if (host_failures_.count(h) && host_failures_[h] > 0) continue;
                if (host_cooldown_until_ms_.count(h) && host_cooldown_until_ms_[h] > now) continue;
            }
            if (pass == 1 && !h.empty() && host_cooldown_until_ms_.count(h) && host_cooldown_until_ms_[h] > now) continue;
            play_link(ui, idx);
            return;
        }
        start = order.begin();
    }
    no_links("No more links to try");
}

player::LinkPreferences PlayerScreen::link_preferences() const {
    player::LinkPreferences p;
    p.prefer_dolby_vision = settings::prefer_dolby_vision(*s_.settings);
    p.prefer_dolby_atmos = settings::prefer_dolby_atmos(*s_.settings);
    p.device_dolby_vision = (s_.device.dolby_vision == true);
    p.device_dolby_atmos = (s_.device.dolby_atmos == true);
    p.device_uhd = (s_.device.uhd_panel != false);
    p.device_hdr = (s_.device.hdr != false);
    p.device_hevc = (s_.device.hevc != false);
    p.device_dts = (s_.device.dts == true);
    p.max_height = settings::preferred_max_height(*s_.settings);
    return p;
}

std::string PlayerScreen::link_label(const runtime::Link &l) const {
    std::string label = l.name.empty() ? l.source : l.name;
    std::string q = runtime::quality_label(l.quality);
    if (q.empty()) {
        if (player::is_4k(l)) q = "4K";
        else if (player::is_1080p(l)) q = "1080p";
        else if (player::is_720p(l)) q = "720p";
    }
    if (!q.empty()) label += "  ·  " + q;
    if (player::is_dolby_vision(l)) label += "  ·  DV";
    if (player::is_dolby_atmos(l)) label += "  ·  Atmos";
    return label;
}

void PlayerScreen::populate_quality_badges(const runtime::Link &link, const wnk::media::PlaybackSnapshot *snap) {
    bool has_stream_metadata = false;
    int stream_width = 0, stream_height = 0, dv_profile = -1, transfer = 0;
    bool atmos = false;
    if (snap && snap->state >= PlayState::Ready) {
        if (snap->format.video) {
            stream_width = snap->format.video->width;
            stream_height = snap->format.video->height;
            dv_profile = snap->format.video->dolby_vision_profile;
            transfer = snap->format.video->colour.transfer;
            has_stream_metadata = true;
        }
        if (stream_width <= 0 || stream_height <= 0) {
            if (const auto *vt = snap->info.best(wnk::media::TrackType::Video)) {
                stream_width = vt->width;
                stream_height = vt->height;
                has_stream_metadata = true;
            }
        }
        if (snap->format.audio) {
            atmos = snap->format.audio->atmos;
            has_stream_metadata = true;
        }
    }
    if (stream_width > 0 && stream_height > 0) {
        stream_w_ = stream_width;
        stream_h_ = stream_height;
        update_right_buttons_visibility();
    }
    if (snap && snap->state >= PlayState::Ready && controller_) {
        const char *bname = controller_->backend_name();
        if (bname && std::strcmp(bname, "ndl-v2") == 0) {
            dv_profile = -1;
            transfer = 0;
        }
    }
    auto info = player::detect_quality_info(link, has_stream_metadata, stream_width, stream_height, dv_profile, transfer, atmos);
    if (info.resolution == detected_quality_.resolution &&
        info.dolby_vision == detected_quality_.dolby_vision &&
        info.hdr == detected_quality_.hdr &&
        info.dolby_atmos == detected_quality_.dolby_atmos &&
        bar_badge_row_ && !bar_badge_row_->children().empty()) {
        return;
    }
    detected_quality_ = info;

    if (!bar_badge_row_) return;
    bar_badge_row_->clear_children();
    const float font_size = 20.0f;
    if (!info.resolution.empty()) {
        auto kind = info.is_4k ? QualityBadge::Kind::Quality4K
                  : info.is_1080p ? QualityBadge::Kind::Quality1080p
                  : info.is_720p ? QualityBadge::Kind::Quality720p
                  : QualityBadge::Kind::QualityGeneric;
        bar_badge_row_->add<QualityBadge>(info.resolution, kind, font_size);
    }
    if (info.dolby_vision) {
        bar_badge_row_->add<QualityBadge>("VISION", QualityBadge::Kind::DolbyVision, font_size * 0.9f);
    } else if (info.hdr) {
        bar_badge_row_->add<QualityBadge>("HDR", QualityBadge::Kind::Hdr, font_size * 0.9f);
    }
    if (info.dolby_atmos) {
        bar_badge_row_->add<QualityBadge>("ATMOS", QualityBadge::Kind::DolbyAtmos, font_size * 0.9f);
    }

    const bool has_any = !info.resolution.empty() || info.dolby_vision || info.hdr || info.dolby_atmos;
    bar_badge_row_->set_visible(has_any);
}

void PlayerScreen::update_right_buttons_visibility() {
    size_t audio_tracks = 0;
    size_t sub_tracks = 0;
    for (const auto &t : tracks_) {
        if (t.type == TrackType::Audio) ++audio_tracks;
        else if (t.type == TrackType::Subtitle && t.subtitle != SubtitleKind::None) ++sub_tracks;
    }
    if (aspect_btn_) aspect_btn_->set_visible(stream_w_ > 0 && stream_h_ > 0);
    if (episodes_btn_) episodes_btn_->set_visible(target_.episodes.size() > 1);
    if (sources_btn_) sources_btn_->set_visible(!links_.empty());
    if (subtitles_btn_) subtitles_btn_->set_visible(!subtitles_.empty() || sub_tracks > 0);
    if (audio_btn_) audio_btn_->set_visible(audio_tracks > 0);
}

void PlayerScreen::show_controls(bool reset_focus) {
    if (Ui *u = this->ui()) {
        last_input_ms_ = u->now_ms();
        if (hud_ && !hud_->visible()) hud_->set_visible(true);
        if (hud_alpha_.value < 0.03f) hud_alpha_.value = 0.03f;
        hud_alpha_.target = 1.0f;
        if (reset_focus && center_play_ && center_row_ && center_row_->visible()) {
            u->focus(center_play_);
            WNK_LOGD(kCat, "player show_controls: focused center_play_");
        }
    }
}

void PlayerScreen::hide_controls(Ui &ui) {
    last_input_ms_ = ui.now_ms() - player_tokens::kControlsHideMs - 100.0;
    if (center_play_) ui.focus(center_play_);
}

int PlayerScreen::seek_seconds(bool controls_hidden) const {
    const long long s = s_.settings->get_int(controls_hidden ? settings::kSeekOff : settings::kSeekOn, 10);
    return static_cast<int>(s > 0 && s <= 600 ? s : 10);
}

int64_t PlayerScreen::seek_us(bool controls_hidden) const {
    return static_cast<int64_t>(seek_seconds(controls_hidden)) * 1000000LL;
}

void PlayerScreen::trigger_skip(Ui &ui, bool forward, bool show_feedback) {
    if (!controller_) return;
    const bool hidden = hud_alpha_.value < 0.5f;
    const int delta_s = seek_seconds(hidden);
    controller_->seek_relative(forward ? static_cast<int64_t>(delta_s) * 1000000LL
                                       : -static_cast<int64_t>(delta_s) * 1000000LL);
    if (show_feedback && seek_feedback_) {
        seek_feedback_->trigger(forward, delta_s, ui.now_ms());
    }
}

bool PlayerScreen::on_action(Ui &ui, const wnk::input::ActionEvent &e) {
    if (!controller_ || e.phase == Phase::Release) return false;
    if (episode_sidebar_ && episode_sidebar_->is_open()) return false;

    const bool hidden = hud_alpha_.value < 0.5f;
    if (hidden) {
        // Task 12 & 16: Controls hidden — do NOT open controls on Left/Right/Rewind/FastForward/PlayPause/OK!
        switch (e.action) {
            case Action::PlayPause:
                if (e.phase == Phase::Press) controller_->toggle_pause();
                return true;
            case Action::Play:
                controller_->play();
                return true;
            case Action::Pause:
                controller_->pause();
                return true;
            case Action::Rewind:
            case Action::Left:
                trigger_skip(ui, false, true);
                return true;
            case Action::FastForward:
            case Action::Right:
                trigger_skip(ui, true, true);
                return true;
            case Action::Confirm:
                if (skip_intro_pill_ && skip_intro_pill_->visible() && skip_intro_pill_->active()) {
                    skip_intro_pill_->click(ui);
                    return true;
                }
                if (next_ep_pill_ && next_ep_pill_->visible() && next_ep_pill_->active()) {
                    next_ep_pill_->click(ui);
                    return true;
                }
                if (e.phase == Phase::Press) {
                    if (controller_->state() == PlayState::Playing) {
                        controller_->pause();
                        show_controls(true);
                    } else {
                        controller_->play();
                    }
                }
                return true;
            case Action::Up:
            case Action::Down:
                show_controls(true);
                return true;
            default:
                return false;
        }
    }

    // Controls are visible:
    if (e.action == Action::Down && buttons_row_ != nullptr && ui.focused() != nullptr &&
        buttons_row_->is_ancestor_of(ui.focused())) {
        hide_controls(ui);
        return true;
    }
    show_controls(false);
    switch (e.action) {
        case Action::PlayPause:
            if (e.phase == Phase::Press) controller_->toggle_pause();
            return true;
        case Action::Play:
            controller_->play();
            return true;
        case Action::Pause:
            controller_->pause();
            return true;
        case Action::Rewind:
            trigger_skip(ui, false, false);
            return true;
        case Action::FastForward:
            trigger_skip(ui, true, false);
            return true;
        default:
            return false;
    }
}

void PlayerScreen::update(Ui &ui, float dt) {
    Screen::update(ui, dt);
    if (held_pending_) {
        held_pending_ = false;
        next_pending_ = false;
        WNK_LOGW(kCat, "player: the TV's video decoder is still held by an earlier video");
        no_links("The TV's video decoder is still held by the previous video. Close the app and open it "
                 "again to play", false);
    }
    if (next_pending_) {
        next_pending_ = false;
        next_mirror(ui);
    }
    if (retry_pending_) {
        retry_pending_ = false;
        if (current_ < links_.size()) play_link(ui, current_);
    }
    if (ended_pending_) {
        ended_pending_ = false;
        if (duration_us_ != kNoTime) position_us_ = duration_us_;
        save_position();
        if (!target_.queue.empty() && s_.settings->get_bool(settings::kAutoplayNext, true)) {
            play_next(ui);
            return;
        }
    }
    if (!controller_) return;

    // Keep spiral skip icons synced with Settings
    const int sec = seek_seconds(false);
    center_rew_->set_seconds(sec);
    center_fwd_->set_seconds(sec);
    bot_rew_->set_seconds(sec);
    bot_fwd_->set_seconds(sec);

    // Only reset 5s timer when pointer actually moves (not while stationary)
    if (ui.pointer_active()) {
        const wnk::Point p = ui.pointer_position();
        if (p.x != last_pointer_pos_.x || p.y != last_pointer_pos_.y) {
            last_pointer_pos_ = p;
            show_controls(false);
        }
    }

    // Reset focus to Play/Pause when a popup dialog closes
    const bool dialog_open = ui.top_dialog() != nullptr;
    if (dialog_was_open_ && !dialog_open) {
        show_controls(true);
    }
    dialog_was_open_ = dialog_open;

    const PlaybackSnapshot s = controller_->snapshot();
    if (playback_start_ms_ == 0 && link_open_ms_ > 0 && torrent_hash_.empty() && !next_pending_ && !retry_pending_ &&
        !held_pending_ && s.state == PlayState::Opening && ui.now_ms() - link_open_ms_ > 12000.0) {
        WNK_LOGW(kCat, "player: link %zu stalled at start (>12s); trying another source", current_);
        errored_.insert(current_);
        if (current_ < links_.size()) {
            const std::string cu = core::canonical_http_url(links_[current_].url);
            if (!cu.empty()) errored_urls_.insert(cu);
        }
        if (pending_seek_us_ <= 0 && last_good_position_us_ > 0) pending_seek_us_ = last_good_position_us_;
        ui.toast("Trying another source…", 2500);
        next_mirror(ui);
        return;
    }
    position_us_ = s.position_us;
    if (s.duration_us > 0) duration_us_ = s.duration_us;
    if (s.state == PlayState::Playing) {
        if (playback_start_ms_ == 0) playback_start_ms_ = ui.now_ms();
        if (pending_seek_us_ > 0 &&
            (s.position_us >= pending_seek_us_ - 30000000 || ui.now_ms() - playback_start_ms_ > 5000.0)) {
            pending_seek_us_ = -1;
        }
        if (s.position_us > 0 && pending_seek_us_ <= 0) last_good_position_us_ = s.position_us;
        if (ui.now_ms() - last_save_ms_ > 10000) {
            last_save_ms_ = ui.now_ms();
            save_position();
        }
    } else if (s.state == PlayState::Paused && s.position_us > 0 && pending_seek_us_ <= 0) {
        last_good_position_us_ = s.position_us;
    }
    if (current_ < links_.size() && (detected_quality_.resolution.empty() || (s.format.video && s.format.video->width > 0))) {
        populate_quality_badges(links_[current_], &s);
    }
    const bool busy = s.state == PlayState::Opening || s.state == PlayState::Seeking || s.buffering;
    if (busy || s.state == PlayState::Playing) {
        if (!screen_on_.held()) screen_on_ = s_.ctx->keep_screen_on("video playing");
    } else if (screen_on_.held()) {
        screen_on_.release();
    }

    // Task 2: While loading/buffering, hide the 3 center buttons and show only the frosted spinner
    spinner_->set_visible(busy);
    center_row_->set_visible(!busy);
    if (was_busy_ && !busy && !dialog_open && !(episode_sidebar_ && episode_sidebar_->is_open()) && center_play_ &&
        ui.focused() != center_play_) {
        ui.focus(center_play_);
    }
    was_busy_ = busy;

    poll_torrent(ui);

    const bool paused = s.state == PlayState::Paused;
    center_play_->set_icon(paused ? "play" : "pause");
    center_play_->set_label(paused ? "Play" : "Pause");
    bot_play_->set_icon(paused ? "play" : "pause");
    bot_play_->set_label(paused ? "Play" : "Pause");

    const bool live = s.duration_us == kNoTime && (s.info.container == "dash" || s.info.container == "hls");
    timeline_->set_times(s.position_us, s.duration_us, live, show_remaining_);

    // Task 14: Auto-hide after 5s of no input (playing OR paused), unless popup/sidebar/scrub/error/ended
    const bool sidebar_open = episode_sidebar_ && episode_sidebar_->is_open();
    const bool keep = s.state == PlayState::Ended || s.state == PlayState::Error ||
                      s.state == PlayState::Stopped || dialog_open ||
                      timeline_->seek_bar().scrubbing() || sidebar_open;
    const bool visible = keep || (ui.now_ms() - last_input_ms_ < player_tokens::kControlsHideMs);

    timeline_->seek_bar().set_active(visible && !sidebar_open);
    hud_alpha_.target = visible ? 1.0f : 0.0f;
    hud_alpha_.step(dt);
    hud_->set_opacity(hud_alpha_.value);
    hud_->set_translation({0.0f, (1.0f - hud_alpha_.value) * player_tokens::kControlsHideShiftY});
    hud_->set_visible(hud_alpha_.value > 0.02f);

    if (visible != was_controls_visible_) {
        was_controls_visible_ = visible;
        if (visible && center_play_ && center_row_->visible()) {
            ui.focus(center_play_);
            WNK_LOGD(kCat, "player update: controls visible -> focused center_play_");
        }
    }

    // Shared backdrop frost scrim
    scrim_alpha_.target = sidebar_open ? 1.0f : 0.0f;
    scrim_alpha_.step(dt);
    shared_scrim_->set_opacity(scrim_alpha_.value);
    shared_scrim_->set_visible(scrim_alpha_.value > 0.01f);

    // Skip Intro & Next Episode pills (work in minimal mode even when HUD is hidden)
    const bool in_intro = !target_.is_trailer && intro_start_us_ >= 0 && intro_end_us_ > intro_start_us_ &&
                          position_us_ >= intro_start_us_ && position_us_ < intro_end_us_ &&
                          !skip_intro_pill_->cancelled();
    if (in_intro && !skip_intro_pill_->active()) skip_intro_pill_->start(ui.now_ms());
    skip_intro_pill_->set_visible(in_intro);

    const bool in_next_window = !target_.queue.empty() && duration_us_ > 0 && position_us_ >= 0 &&
                                (duration_us_ - position_us_) <= player_tokens::kNextEpisodeLeadUs &&
                                !next_ep_pill_->cancelled();
    if (in_next_window && !next_ep_pill_->active()) next_ep_pill_->start(ui.now_ms());
    next_ep_pill_->set_visible(in_next_window);

    pills_layer_->set_visible(in_intro || in_next_window);

    // Title block animates smoothly upward when Skip Intro pill is visible
    title_shift_y_.target = in_intro ? -66.0f : 0.0f;
    title_shift_y_.step(dt);
    title_block_->set_translation({0.0f, title_shift_y_.value});

    subs_view_->set_bottom_margin(visible ? 0.34f : 0.07f);
}

void PlayerScreen::toggle_aspect_mode() {
    const AspectMode next = (aspect_mode_ == AspectMode::Original) ? AspectMode::Fill : AspectMode::Original;
    apply_aspect_mode(next);
}

void PlayerScreen::apply_aspect_mode(AspectMode mode) {
    aspect_mode_ = mode;
    if (aspect_btn_) {
        if (mode == AspectMode::Fill) {
            aspect_btn_->set_icon("aspect-orig");
            aspect_btn_->set_label("Original");
        } else {
            aspect_btn_->set_icon("aspect");
            aspect_btn_->set_label("Fit to screen");
        }
    }
    if (!controller_) return;
    if (mode == AspectMode::Fill && stream_w_ > 0 && stream_h_ > 0) {
        const float canvas_ar = 1920.0f / 1080.0f;
        const float video_ar = static_cast<float>(stream_w_) / static_cast<float>(stream_h_);
        if (video_ar > canvas_ar) {
            const float w = 1080.0f * video_ar;
            controller_->set_video_area({(1920.0f - w) * 0.5f, 0.0f, w, 1080.0f});
        } else {
            const float h = 1920.0f / video_ar;
            controller_->set_video_area({0.0f, (1080.0f - h) * 0.5f, 1920.0f, h});
        }
    } else {
        controller_->set_video_area({0, 0, 1920, 1080});
    }
}

void PlayerScreen::open_sources(Ui &ui) {
    auto d = std::make_unique<GlassDialog>("Sources", loading_ ? "Still loading links…" : std::string());
    d->set_player_style(true);
    Dialog *dlg = d.get();
    auto &scroll = d->body().add<ScrollView>();
    scroll.set_height(Dim::fixed(560));
    auto &list = scroll.add<Column>(8);
    View *current = nullptr;
    for (size_t i : player::sort_links(links_, link_preferences())) {
        const auto &l = links_[i];
        std::string text = link_label(l);
        if (!player::playable(l)) text += "  ·  not supported (" + player::unsupported_reason(l) + ")";
        else if (errored_.count(i)) text += "  ·  failed";
        auto &b = list.add<PillButton>(text, i == current_ ? "check" : "", PillButton::Style::Glass, [this, dlg, i](Ui &u) {
            dlg->dismiss(u);
            if (player::playable(links_[i])) {
                if (controller_ && position_us_ > 0) {
                    pending_seek_us_ = position_us_;
                    pending_was_paused_ = (controller_->state() == PlayState::Paused);
                }
                errored_.erase(i);
                started_ = true;
                play_link(u, i);
            }
        }, 60);
        b.set_selected(i == current_);
        b.name = "sources." + std::to_string(i);
        if (i == current_) current = &b;
    }
    d->add_button("Close");
    ui.show_dialog(std::move(d));
    if (current) ui.focus(current);
}

void PlayerScreen::open_subtitles(Ui &ui) {
    auto d = std::make_unique<GlassDialog>("Subtitles");
    d->set_player_style(true);
    Dialog *dlg = d.get();
    auto &scroll = d->body().add<ScrollView>();
    scroll.set_height(Dim::fixed(560));
    auto &list = scroll.add<Column>(8);
    const int embedded = controller_ ? controller_->subtitle_track() : -1;
    auto &off = list.add<PillButton>("Off", external_sub_ < 0 && embedded < 0 ? "check" : "", PillButton::Style::Glass,
                                     [this, dlg](Ui &u) {
                                         external_sub_ = -1;
                                         if (controller_) controller_->set_subtitle_track(-1);
                                         dlg->dismiss(u);
                                     },
                                     60);
    off.set_selected(external_sub_ < 0 && embedded < 0);
    for (size_t i = 0; i < subtitles_.size(); i++) {
        const auto &sub = subtitles_[i];
        const bool sel = external_sub_ == static_cast<int>(i);
        auto &b = list.add<PillButton>(sub.lang.empty() ? "Subtitle " + std::to_string(i + 1) : sub.lang,
                                       sel ? "check" : "", PillButton::Style::Glass,
                                       [this, dlg, i](Ui &u) {
                                           dlg->dismiss(u);
                                           select_external_subtitle(u, i);
                                       },
                                       60);
        b.set_selected(sel);
        b.name = "subs.file." + std::to_string(i);
    }
    for (const TrackInfo &t : tracks_) {
        if (t.type != TrackType::Subtitle || t.subtitle == SubtitleKind::None) continue;
        const int index = t.index;
        const bool sel = external_sub_ < 0 && embedded == index;
        auto &b = list.add<PillButton>(track_name(t), sel ? "check" : "", PillButton::Style::Glass,
                                       [this, dlg, index](Ui &u) {
                                           external_sub_ = -1;
                                           if (controller_) controller_->set_subtitle_track(index);
                                           dlg->dismiss(u);
                                       },
                                       60);
        b.set_selected(sel);
        b.name = "subs.track." + std::to_string(index);
    }
    d->add_button("Sync", [this](Ui &u) { open_subtitle_delay(u); });
    d->add_button("Close");
    ui.show_dialog(std::move(d));
}

void PlayerScreen::select_external_subtitle(Ui &ui, size_t index) {
    if (index >= subtitles_.size() || !s_.http) return;
    wnk::net::HttpRequest req;
    req.url = core::canonical_http_url(subtitles_[index].url);
    req.max_response_bytes = 8u << 20;
    req.timeout_ms = 30000;
    req.headers.clear();
    bool own_agent = false;
    for (const auto &[k, v] : subtitles_[index].headers) {
        own_agent = own_agent || strcasecmp(k.c_str(), "User-Agent") == 0;
        req.headers.emplace_back(k, v);
    }
    if (!own_agent) req.headers.emplace_back("User-Agent", player::kCloudStreamUserAgent);
    ui.toast("Loading subtitles…", 1500);
    const bool sent = s_.http->send(req, {}, life_.weak(), [this, index](wnk::net::HttpResponse res) {
        Ui *u = this->ui();
        if (!res.ok()) {
            if (u) u->toast("Subtitles could not be downloaded.");
            return;
        }
        std::vector<SubtitleCue> cues;
        std::string error;
        if (!player::parse_subtitle_file(res.body, &cues, &error)) {
            WNK_LOGW(kCat, "subtitle file %zu: %s", index, error.c_str());
            if (u) u->toast("This subtitle format is not supported.");
            return;
        }
        external_cues_.clear();
        for (auto &c : cues) external_cues_.push_back(std::make_shared<const SubtitleCue>(std::move(c)));
        external_sub_ = static_cast<int>(index);
        if (controller_) controller_->set_subtitle_track(-1);
        WNK_LOGI(kCat, "subtitle file %zu: %zu cues", index, external_cues_.size());
    });
    if (!sent) ui.toast("Subtitles could not be downloaded.");
}

void PlayerScreen::auto_select_subtitles() {
    if (subs_auto_done_ || !controller_) return;
    subs_auto_done_ = true;
    const std::string tag = settings::subtitle_language(*s_.settings);
    if (tag.empty()) return;
    std::vector<size_t> order(subtitles_.size());
    for (size_t i = 0; i < order.size(); i++) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [this](size_t a, size_t b) { return subtitles_[a].lang < subtitles_[b].lang; });
    for (size_t i : order) {
        if (!settings::subtitle_matches(subtitles_[i].lang, tag)) continue;
        WNK_LOGI(kCat, "subtitles: auto-selecting file %zu (%s)", i, tag.c_str());
        if (Ui *u = this->ui()) select_external_subtitle(*u, i);
        return;
    }
    for (const TrackInfo &t : tracks_) {
        if (t.type != TrackType::Subtitle || t.subtitle == SubtitleKind::None) continue;
        if (settings::subtitle_matches(t.language, tag) || settings::subtitle_matches(t.title, tag)) {
            WNK_LOGI(kCat, "subtitles: auto-selecting track %d (%s)", t.index, tag.c_str());
            controller_->set_subtitle_track(t.index);
            return;
        }
    }
}

void PlayerScreen::auto_select_audio() {
    if (!controller_) return;
    int best_idx = -1;
    int best_score = -100000;
    size_t audio_count = 0;
    const std::string pref_lang = settings::subtitle_language(*s_.settings);
    const bool allow_dts = (s_.device.dts == true);
    const bool allow_atmos = (s_.device.dolby_atmos == true);
    for (const TrackInfo &t : tracks_) {
        if (t.type != TrackType::Audio) continue;
        ++audio_count;
        int sc = 0;
        if (!t.decodable && !t.ac3_encodable) sc -= 500;
        const std::string lbl = t.codec_label + " " + t.title;
        const bool is_dts = lbl.find("dts") != std::string::npos || lbl.find("DTS") != std::string::npos;
        if (is_dts && !allow_dts) sc -= 300;
        if (!pref_lang.empty() &&
            (settings::subtitle_matches(t.language, pref_lang) || settings::subtitle_matches(t.title, pref_lang))) {
            sc += 1000;
        }
        sc += std::clamp(t.channels, 0, 8) * 10;
        if (t.codec == CodecId::Eac3 && allow_atmos) sc += 5;
        if (t.is_default) sc += 3;
        if (sc > best_score) {
            best_score = sc;
            best_idx = t.index;
        }
    }
    if (audio_count > 1 && best_idx >= 0) {
        const auto snap = controller_->snapshot();
        if (snap.audio_track != best_idx) {
            WNK_LOGI(kCat, "audio: auto-selecting track %d (score=%d of %zu tracks)", best_idx, best_score, audio_count);
            controller_->set_audio_track(best_idx);
        }
    }
}

void PlayerScreen::open_subtitle_delay(Ui &ui) {
    auto d = std::make_unique<GlassDialog>("Subtitle sync", "Left and Right move the subtitles by a tenth of a second: positive shows them later, negative earlier.");
    d->set_player_style(true);
    auto &slider = d->body().add<Slider>("Delay", -10.0f, 10.0f, 0.1f, static_cast<float>(sub_delay_us_) / 1e6f,
                                         [this](Ui &, float v) { sub_delay_us_ = std::llround(v * 10.0f) * 100000; });
    slider.set_format([](float v) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%+.1f s", v);
        return std::string(buf);
    });
    slider.set_width(Dim::fixed(GlassDialog::kContentWidth));
    slider.name = "subs.delay";
    Slider *sp = &slider;
    d->add_button("Reset", [this](Ui &) { sub_delay_us_ = 0; });
    d->add_button("Done");
    ui.show_dialog(std::move(d));
    ui.focus(sp);
}

void PlayerScreen::open_audio(Ui &ui) {
    if (!controller_) return;
    const PlaybackSnapshot snap = controller_->snapshot();
    auto d = std::make_unique<GlassDialog>("Audio");
    d->set_player_style(true);
    Dialog *dlg = d.get();
    size_t count = 0;
    View *current = nullptr;
    for (const TrackInfo &t : tracks_) {
        if (t.type != TrackType::Audio) continue;
        ++count;
        const int index = t.index;
        const bool sel = index == snap.audio_track;
        auto &b = d->body().add<PillButton>(track_name(t), sel ? "check" : "", PillButton::Style::Glass,
                                            [this, dlg, index](Ui &u) {
                                                if (controller_) controller_->set_audio_track(index);
                                                dlg->dismiss(u);
                                            },
                                            60);
        b.set_selected(sel);
        if (sel) current = &b;
    }
    if (count == 0) d->body().add<Label>("No audio tracks to choose from.").set_muted(true);
    d->add_button("Close");
    ui.show_dialog(std::move(d));
    if (current) ui.focus(current);
}

void PlayerScreen::save_position() {
    if (target_.is_trailer) return;
    if (!started_ || playback_start_ms_ == 0 || position_us_ == kNoTime || duration_us_ == kNoTime ||
        duration_us_ <= 0 || position_us_ < 0) {
        return;
    }
    if (position_us_ == 0 && last_good_position_us_ > 0) return;
    if (target_.show.url.empty()) return;
    library::EpisodeRef cur{target_.data, target_.subtitle, target_.season, target_.episode};
    std::optional<library::EpisodeRef> next;
    if (!target_.queue.empty()) next = target_.queue.front();
    const int64_t pos = position_us_ / 1000, dur = duration_us_ / 1000;
    s_.library->update([&](library::Library &lib) {
        lib.set_view_pos_and_resume(target_.show, cur, next, pos, dur, library::now_ms());
    });
}

void PlayerScreen::play_next(Ui &ui) {
    if (target_.queue.empty()) return;
    if (target_.index + 1 < target_.episodes.size()) {
        WNK_LOGI(kCat, "player: next episode");
        play_episode(ui, target_.index + 1);
        return;
    }
    save_position();
    app::PlayTarget t = target_;
    const library::EpisodeRef n = t.queue.front();
    t.queue.erase(t.queue.begin());
    t.data = n.data;
    t.subtitle = n.name;
    t.season = n.season;
    t.episode = n.episode;
    WNK_LOGI(kCat, "player: next episode");
    s_.router->replace_player(ui, t);
}

void PlayerScreen::play_episode(Ui &ui, size_t index) {
    if (index >= target_.episodes.size()) return;
    save_position();
    app::PlayTarget t = target_;
    const library::EpisodeRef &n = t.episodes[index];
    t.index = index;
    t.data = n.data;
    t.subtitle = n.name;
    t.season = n.season;
    t.episode = n.episode;
    t.queue.assign(t.episodes.begin() + static_cast<std::ptrdiff_t>(index) + 1, t.episodes.end());
    s_.router->replace_player(ui, t);
}

void PlayerScreen::open_episodes(Ui &ui) {
    if (!episode_sidebar_) return;
    scrim_alpha_.target = 1.0f;
    episode_sidebar_->open(ui);
}

void PlayerScreen::pause_for_background() {
    save_position();
    if (!controller_) return;
    const PlayState st = controller_->state();
    resume_on_return_ = st == PlayState::Playing || st == PlayState::Seeking;
    controller_->pause_and_release();
}

void PlayerScreen::return_from_background() {
    if (!controller_ || !resume_on_return_) return;
    resume_on_return_ = false;
    controller_->play();
}

}  // namespace csweb::ui
