// SPDX-License-Identifier: GPL-3.0-or-later
#include "net/tmdb_service.hpp"

#include "settings/preferences.hpp"
#include "wnk/log.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <nlohmann/json.hpp>

namespace csweb::net {

namespace {
constexpr const char *kCat = "tmdb";
constexpr double kCacheTtlMs = 7.0 * 24.0 * 3600.0 * 1000.0;  // 7 days

double now_epoch_ms() {
    using namespace std::chrono;
    return static_cast<double>(duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count());
}

std::string trim_copy(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

bool is_v3_hex(const std::string &k) {
    if (k.size() != 32) return false;
    for (unsigned char c : k) {
        if (!std::isxdigit(c)) return false;
    }
    return true;
}

std::string url_encode(const std::string &s) {
    static const char *hex = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size() * 2);
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else if (c == ' ') {
            out.push_back('+');
        } else {
            out.push_back('%');
            out.push_back(hex[(c >> 4) & 0xF]);
            out.push_back(hex[c & 0xF]);
        }
    }
    return out;
}

std::string norm_title(const std::string &s) {
    std::string out;
    out.reserve(s.size());
    bool space = true;
    for (unsigned char c : s) {
        if (std::isalnum(c)) {
            out.push_back(static_cast<char>(std::tolower(c)));
            space = false;
        } else if (!space) {
            out.push_back(' ');
            space = true;
        }
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

wnk::net::HttpRequest make_tmdb_req(const std::string &path_and_query, const std::string &raw_key, bool alt_host = false) {
    const std::string key = trim_copy(raw_key);
    const std::string base = alt_host ? "https://api.tmdb.org/3" : "https://api.themoviedb.org/3";
    wnk::net::HttpRequest req;
    req.method = "GET";
    req.connect_timeout_ms = 10000;
    req.timeout_ms = 15000;
    if (is_v3_hex(key)) {
        const char sep = (path_and_query.find('?') == std::string::npos) ? '?' : '&';
        req.url = base + path_and_query + sep + "api_key=" + key;
    } else {
        req.url = base + path_and_query;
        req.headers.push_back({"Authorization", "Bearer " + key});
    }
    req.headers.push_back({"Accept", "application/json"});
    return req;
}

int parse_year(const std::string &date) {
    if (date.size() < 4) return 0;
    try {
        return std::stoi(date.substr(0, 4));
    } catch (...) {
        return 0;
    }
}

runtime::Details parse_tmdb_full(const nlohmann::json &j, bool is_movie, const std::string &img_base,
                                 const std::string &poster_size, const std::string &backdrop_size) {
    runtime::Details d;
    d.type = is_movie ? "Movie" : "TvSeries";
    d.name = j.value(is_movie ? "title" : "name", "");
    d.plot = j.value("overview", "");
    if (j.contains("poster_path") && j["poster_path"].is_string()) {
        d.poster_url = img_base + poster_size + j["poster_path"].get<std::string>();
    }
    if (j.contains("backdrop_path") && j["backdrop_path"].is_string()) {
        d.background_url = img_base + backdrop_size + j["backdrop_path"].get<std::string>();
    }
    d.year = parse_year(j.value(is_movie ? "release_date" : "first_air_date", ""));
    if (is_movie && j.contains("runtime") && j["runtime"].is_number_integer()) {
        d.duration = j["runtime"].get<int>();
    } else if (!is_movie && j.contains("episode_run_time") && j["episode_run_time"].is_array() &&
               !j["episode_run_time"].empty() && j["episode_run_time"][0].is_number_integer()) {
        d.duration = j["episode_run_time"][0].get<int>();
    }
    if (j.contains("vote_average") && j["vote_average"].is_number() && j["vote_average"].get<double>() > 0.0) {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "%.1f", j["vote_average"].get<double>());
        d.score = buf;
    }
    if (j.contains("genres") && j["genres"].is_array()) {
        for (const auto &g : j["genres"]) {
            if (g.is_object() && g.contains("name") && g["name"].is_string()) {
                d.tags.push_back(g["name"].get<std::string>());
            }
        }
    }
    // Best backdrop & English/neutral PNG logo from images
    if (j.contains("images") && j["images"].is_object()) {
        const auto &imgs = j["images"];
        if (imgs.contains("backdrops") && imgs["backdrops"].is_array() && !imgs["backdrops"].empty()) {
            const nlohmann::json *best_bd = nullptr;
            double best_score = -1.0;
            for (const auto &b : imgs["backdrops"]) {
                if (!b.is_object() || !b.contains("file_path") || !b["file_path"].is_string()) continue;
                const std::string lang = b.contains("iso_639_1") && b["iso_639_1"].is_string()
                                             ? b["iso_639_1"].get<std::string>()
                                             : "";
                double sc = b.value("vote_average", 0.0);
                if (lang.empty()) sc += 2.0;  // prefer textless backdrop
                else if (lang == "en") sc += 1.0;
                if (!best_bd || sc > best_score) {
                    best_bd = &b;
                    best_score = sc;
                }
            }
            if (best_bd) d.background_url = img_base + backdrop_size + (*best_bd)["file_path"].get<std::string>();
        }
        if (imgs.contains("logos") && imgs["logos"].is_array()) {
            const nlohmann::json *best_lg = nullptr;
            double best_score = -1.0;
            for (const auto &l : imgs["logos"]) {
                if (!l.is_object() || !l.contains("file_path") || !l["file_path"].is_string()) continue;
                const std::string fp = l["file_path"].get<std::string>();
                if (fp.size() >= 4 && fp.substr(fp.size() - 4) == ".svg") continue;  // prefer PNG
                const double ar = l.value("aspect_ratio", 1.0);
                if (ar > 8.0) continue;
                const std::string lang = l.contains("iso_639_1") && l["iso_639_1"].is_string()
                                             ? l["iso_639_1"].get<std::string>()
                                             : "";
                double sc = l.value("vote_average", 0.0) + std::min(ar, 4.0) * 0.25;
                if (lang == "en") sc += 3.0;
                else if (lang.empty()) sc += 1.5;
                if (!best_lg || sc > best_score) {
                    best_lg = &l;
                    best_score = sc;
                }
            }
            if (best_lg) d.logo_url = img_base + "w500" + (*best_lg)["file_path"].get<std::string>();
        }
    }
    // Cast (w185)
    if (j.contains("credits") && j["credits"].is_object() && j["credits"].contains("cast") &&
        j["credits"]["cast"].is_array()) {
        for (const auto &c : j["credits"]["cast"]) {
            if (!c.is_object()) continue;
            runtime::Actor a;
            a.name = c.value("name", "");
            a.role = c.value("character", "");
            if (c.contains("profile_path") && c["profile_path"].is_string()) {
                a.image = img_base + "w185" + c["profile_path"].get<std::string>();
            }
            if (!a.name.empty()) d.actors.push_back(std::move(a));
            if (d.actors.size() >= 20) break;
        }
    }
    return d;
}
}  // namespace

TmdbService &TmdbService::shared() {
    static TmdbService inst;
    return inst;
}

bool TmdbService::is_default_excluded(const std::string &provider) {
    return provider == "StreamPlay" || provider == "StreamPlay-Anime";
}

std::set<std::string> TmdbService::selected_plugins(settings::SettingsStore &store,
                                                    const std::vector<std::string> &all_providers) {
    std::set<std::string> sel = settings::get_set(store, settings::kTmdbPlugins, {});
    std::set<std::string> seen = settings::get_set(store, settings::kTmdbPluginsSeen, {});
    bool changed = false;
    for (const auto &p : all_providers) {
        if (p.empty() || seen.count(p) > 0) continue;
        seen.insert(p);
        if (!is_default_excluded(p)) sel.insert(p);
        changed = true;
    }
    if (changed) {
        settings::put_set(store, settings::kTmdbPlugins, sel);
        settings::put_set(store, settings::kTmdbPluginsSeen, seen);
        store.set(settings::kTmdbPluginsInit, true);
    }
    return sel;
}

bool TmdbService::is_enabled_for(settings::SettingsStore *store, const std::string &provider,
                                 const std::vector<std::string> &all_providers) {
    if (!store || !store->get_bool(settings::kTmdbEnabled, false)) return false;
    if (trim_copy(store->get_string(settings::kTmdbApiKey, "")).empty()) return false;
    if (all_providers.empty()) {
        const std::set<std::string> seen = settings::get_set(*store, settings::kTmdbPluginsSeen, {});
        if (seen.count(provider) == 0) return !is_default_excluded(provider);
        const std::set<std::string> sel = settings::get_set(*store, settings::kTmdbPlugins, {});
        return sel.count(provider) > 0;
    }
    const std::set<std::string> sel = selected_plugins(*store, all_providers);
    return sel.count(provider) > 0;
}

std::string TmdbService::mask_key(const std::string &key) {
    const std::string k = trim_copy(key);
    if (k.empty()) return "";
    const std::string tail = k.size() > 4 ? k.substr(k.size() - 4) : k;
    return "••••••••••••" + tail;
}

void TmdbService::verify_key(wnk::net::HttpClient *http, const std::string &key, wnk::async::Lifetime::Weak owner,
                             std::function<void(bool ok, const std::string &error, bool network_err)> on_done) {
    const std::string k = trim_copy(key);
    if (k.empty()) {
        on_done(false, "Please enter an API key.", false);
        return;
    }
    if (!http) {
        on_done(false, "Couldn't verify, check your connection.", true);
        return;
    }
    wnk::net::HttpRequest req = make_tmdb_req("/configuration", k);
    ++request_count_;
    const bool sent = http->send(
        std::move(req), wnk::async::CancellationToken{}, std::move(owner),
        [this, on_done](wnk::net::HttpResponse resp) {
            if (resp.error != wnk::net::NetError::None) {
                on_done(false, "Couldn't verify, check your connection.", true);
                return;
            }
            if (resp.status == 200) {
                nlohmann::json j = nlohmann::json::parse(resp.body, nullptr, false);
                if (j.is_object() && j.contains("images") && j["images"].is_object()) {
                    const auto &imgs = j["images"];
                    const std::string base = imgs.value("secure_base_url", "");
                    if (!base.empty()) img_base_ = base;
                    auto pick_size = [](const nlohmann::json &arr, const std::vector<const char *> &prefs,
                                        const char *fallback) -> std::string {
                        if (!arr.is_array()) return fallback;
                        for (const char *want : prefs) {
                            for (const auto &v : arr) {
                                if (v.is_string() && v.get<std::string>() == want) return want;
                            }
                        }
                        return fallback;
                    };
                    if (imgs.contains("poster_sizes")) {
                        poster_size_ = pick_size(imgs["poster_sizes"], {"w780", "w500", "original"}, "w500");
                    }
                    if (imgs.contains("backdrop_sizes")) {
                        backdrop_size_ = pick_size(imgs["backdrop_sizes"], {"w1280", "w780", "original"}, "w1280");
                    }
                    config_loaded_ = true;
                }
                on_done(true, "", false);
                return;
            }
            if (resp.status == 401 || resp.status == 403) {
                on_done(false, "Invalid API key", false);
                return;
            }
            on_done(false, "Couldn't verify (HTTP " + std::to_string(resp.status) + ")", true);
        });
    if (!sent) on_done(false, "Couldn't verify, check your connection.", true);
}

void TmdbService::resolve(wnk::net::HttpClient *http, settings::SettingsStore *store, wnk::storage::KeyValueStore *,
                          const std::string &provider, const runtime::SearchResult &item, bool is_movie_hint,
                          wnk::async::Lifetime::Weak owner,
                          std::function<void(std::optional<runtime::Details>)> on_done) {
    if (!http || !store || !store->get_bool(settings::kTmdbEnabled, false)) {
        on_done(std::nullopt);
        return;
    }
    const std::string key = trim_copy(store->get_string(settings::kTmdbApiKey, ""));
    if (key.empty() || item.name.empty()) {
        on_done(std::nullopt);
        return;
    }
    const std::string nt = norm_title(item.name);
    if (nt.empty()) {
        on_done(std::nullopt);
        return;
    }
    const std::string ckey = "tmdb:v1:" + nt + ":" + std::to_string(item.year) + ":" + (is_movie_hint ? "m" : "t");
    const double now = now_epoch_ms();
    if (auto it = mem_cache_.find(ckey); it != mem_cache_.end() && (now - it->second.saved_ms) < kCacheTtlMs) {
        on_done(it->second.details);
        return;
    }
    auto &waiters = inflight_[ckey];
    waiters.push_back(std::move(on_done));
    if (waiters.size() > 1) return;

    auto finish = [this, ckey](std::optional<runtime::Details> res) {
        auto it = inflight_.find(ckey);
        if (it == inflight_.end()) return;
        auto cbs = std::move(it->second);
        inflight_.erase(it);
        for (auto &cb : cbs) cb(res);
    };

    const bool allow_alt = (item.type == "Anime" || item.type.empty());
    search_and_fetch(http, key, provider, item, is_movie_hint, allow_alt, 1, ckey, std::move(owner), std::move(finish));
}

void TmdbService::search_and_fetch(wnk::net::HttpClient *http, const std::string &key, const std::string &provider,
                                   const runtime::SearchResult &item, bool is_movie, bool allow_alt_type,
                                   int net_retries, const std::string &ckey, wnk::async::Lifetime::Weak owner,
                                   std::function<void(std::optional<runtime::Details>)> finish) {
    const std::string nt = norm_title(item.name);
    const std::string ep = is_movie ? "/search/movie" : "/search/tv";
    const std::string q = ep + "?query=" + url_encode(item.name) + "&include_adult=false";

    ++request_count_;
    WNK_LOGI(kCat, "tmdb search: provider=%s type=%s title='%s' year=%d (reqs=%zu)", provider.c_str(),
             is_movie ? "movie" : "tv", item.name.c_str(), item.year, request_count_);
    const bool sent = http->send(
        make_tmdb_req(q, key, false), wnk::async::CancellationToken{}, owner,
        [this, http, key, provider, nt, item, is_movie, allow_alt_type, net_retries, ckey, owner,
         finish](wnk::net::HttpResponse sr) {
            if (!sr.ok()) {
                if (sr.status == 0 && net_retries > 0) {
                    WNK_LOGW(kCat, "tmdb search transient err=%d, retrying: provider=%s title='%s'",
                             static_cast<int>(sr.error), provider.c_str(), item.name.c_str());
                    search_and_fetch(http, key, provider, item, is_movie, allow_alt_type, net_retries - 1, ckey, owner,
                                     finish);
                    return;
                }
                WNK_LOGW(kCat, "tmdb search failed: provider=%s status=%ld err=%d", provider.c_str(), sr.status,
                         static_cast<int>(sr.error));
                finish(std::nullopt);
                return;
            }
            nlohmann::json sj = nlohmann::json::parse(sr.body, nullptr, false);
            int best_id = 0;
            int best_score = -1;
            bool best_exact = false;
            if (sj.is_object() && sj.contains("results") && sj["results"].is_array()) {
                for (const auto &r : sj["results"]) {
                    if (!r.is_object() || !r.contains("id") || !r["id"].is_number_integer()) continue;
                    const std::string rname = r.value(is_movie ? "title" : "name", "");
                    const std::string orig = r.value(is_movie ? "original_title" : "original_name", "");
                    const std::string nr = norm_title(rname);
                    const std::string no = norm_title(orig);
                    const bool exact = (nr == nt || (!no.empty() && no == nt));
                    int sc = exact ? 100
                                   : (nr.find(nt) != std::string::npos || nt.find(nr) != std::string::npos ? 60 : 10);
                    const int ry = parse_year(r.value(is_movie ? "release_date" : "first_air_date", ""));
                    if (item.year > 0 && ry > 0) {
                        const int diff = std::abs(ry - item.year);
                        if (diff == 0) sc += 40;
                        else if (diff == 1) sc += 20;
                        else if (diff > 2) sc -= 50;
                        else sc -= 20;
                    }
                    if (sc > best_score) {
                        best_score = sc;
                        best_id = r["id"].get<int>();
                        best_exact = exact;
                    }
                }
            }
            const int min_score = best_exact ? 50 : 60;
            if (best_id <= 0 || best_score < min_score) {
                if (allow_alt_type) {
                    search_and_fetch(http, key, provider, item, !is_movie, false, net_retries, ckey, owner, finish);
                    return;
                }
                WNK_LOGI(kCat, "tmdb no match: provider=%s type=%s title='%s' best_score=%d", provider.c_str(),
                         is_movie ? "movie" : "tv", item.name.c_str(), best_score);
                finish(std::nullopt);
                return;
            }
            const std::string detail_path =
                std::string(is_movie ? "/movie/" : "/tv/") + std::to_string(best_id) +
                "?append_to_response=images,credits,videos,release_dates,content_ratings&include_image_language=en,null";
            ++request_count_;
            const bool sent2 = http->send(
                make_tmdb_req(detail_path, key, false), wnk::async::CancellationToken{}, owner,
                [this, provider, best_id, best_score, is_movie, ckey, finish](wnk::net::HttpResponse dr) {
                    if (!dr.ok()) {
                        WNK_LOGW(kCat, "tmdb details failed: provider=%s id=%d status=%ld", provider.c_str(), best_id,
                                 dr.status);
                        finish(std::nullopt);
                        return;
                    }
                    nlohmann::json dj = nlohmann::json::parse(dr.body, nullptr, false);
                    if (!dj.is_object()) {
                        finish(std::nullopt);
                        return;
                    }
                    runtime::Details d = parse_tmdb_full(dj, is_movie, img_base_, poster_size_, backdrop_size_);
                    WNK_LOGI(kCat,
                             "tmdb resolved: provider=%s id=%d (%s score=%d) bg=%d (%s) poster=%d (%s) logo=%d "
                             "actors=%zu",
                             provider.c_str(), best_id, is_movie ? "movie" : "tv", best_score,
                             d.background_url.empty() ? 0 : 1, backdrop_size_.c_str(),
                             d.poster_url.empty() ? 0 : 1, poster_size_.c_str(), d.logo_url.empty() ? 0 : 1,
                             d.actors.size());
                    const double ts = now_epoch_ms();
                    mem_cache_[ckey] = {d, ts};
                    finish(d);
                });
            if (!sent2) finish(std::nullopt);
        });
    if (!sent) finish(std::nullopt);
}

}  // namespace csweb::net
