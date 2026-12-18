// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "runtime/runtime_types.hpp"
#include "settings/settings_store.hpp"
#include "wnk/async/async.hpp"
#include "wnk/net/http.hpp"
#include "wnk/storage/kv.hpp"

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace csweb::net {

class TmdbService {
 public:
    static TmdbService &shared();

    // Default excluded plugins (already supply TMDB data).
    static bool is_default_excluded(const std::string &provider);

    // Ensure default plugin selection is initialized once from the installed provider list.
    static std::set<std::string> selected_plugins(settings::SettingsStore &store,
                                                  const std::vector<std::string> &all_providers);

    static bool is_enabled_for(settings::SettingsStore *store, const std::string &provider,
                               const std::vector<std::string> &all_providers = {});

    // Mask API key: bullets + last 4 chars.
    static std::string mask_key(const std::string &key);

    // Verify a v3 (32 hex) or v4 (eyJ...) TMDB key via GET /3/configuration. Never logs the key.
    void verify_key(wnk::net::HttpClient *http, const std::string &key, wnk::async::Lifetime::Weak owner,
                    std::function<void(bool ok, const std::string &error, bool network_err)> on_done);

    // Resolve TMDB metadata (backdrop w1280, poster w500, logo w500, cast w185, overview, genres,
    // runtime, rating, release date, certification) for Home hero / Details page ONLY.
    void resolve(wnk::net::HttpClient *http, settings::SettingsStore *store, wnk::storage::KeyValueStore *kv,
                 const std::string &provider, const runtime::SearchResult &item, bool is_movie_hint,
                 wnk::async::Lifetime::Weak owner,
                 std::function<void(std::optional<runtime::Details>)> on_done);

    size_t request_count() const { return request_count_; }

 private:
    struct CacheEntry {
        runtime::Details details;
        double saved_ms = 0.0;
    };
    void search_and_fetch(wnk::net::HttpClient *http, const std::string &key, const std::string &provider,
                          const runtime::SearchResult &item, bool is_movie, bool allow_alt_type, int net_retries,
                          const std::string &ckey, wnk::async::Lifetime::Weak owner,
                          std::function<void(std::optional<runtime::Details>)> finish);
    std::unordered_map<std::string, CacheEntry> mem_cache_;
    std::unordered_map<std::string, std::vector<std::function<void(std::optional<runtime::Details>)>>> inflight_;
    std::string img_base_ = "https://image.tmdb.org/t/p/";
    std::string poster_size_ = "w780";
    std::string backdrop_size_ = "w1280";
    bool config_loaded_ = false;
    size_t request_count_ = 0;
    double next_allowed_ms_ = 0.0;
};

}  // namespace csweb::net
