// SPDX-License-Identifier: GPL-3.0-or-later
//
// Local profiles, as CloudStream's accounts (DataStoreHelper.Account, AccountSelectActivity):
// one profile always exists, others get the next key index; one is selected. Each profile has its
// own library (bookmarks, resume, positions), home source, type chips and search history; settings
// are shared. A profile may be locked with a 4-digit PIN (stored as salted SHA-256).
#pragma once

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

namespace csweb::profiles {

enum class AvatarType { Art, Initials };

inline constexpr int kAvatarColours = 8;
inline constexpr int kArtCount = 12;
inline constexpr size_t kMaxProfileName = 20;

struct Profile {
    int key_index = 0;
    std::string name;
    AvatarType avatar_type = AvatarType::Initials;
    int art_id = 1;           // 1..12 when avatar_type == Art
    int initials_color = 0;   // 0..kAvatarColours-1 (migrated from legacy imageIndex)
    int image_index = 0;      // kept in sync with initials_color for compatibility
    std::string pin_hash;     // empty: not locked
    std::string pin_salt;     // empty only for migrated legacy unsalted SHA-256 hashes
    bool locked() const { return !pin_hash.empty(); }
};

class Profiles {
 public:
    static Profiles from_json(const nlohmann::json &j);
    nlohmann::json to_json() const;

    const std::vector<Profile> &all() const { return list_; }
    const Profile *find(int key_index) const;
    const Profile &current() const;
    int selected() const { return selected_; }
    bool select(int key_index);  // false if there is no such profile

    bool name_taken(const std::string &name, int exclude_key = -1) const;

    Profile &add(const std::string &name);
    Profile &add_configured(const std::string &name, AvatarType type, int art_id, int initials_color,
                            const std::string &pin = {});
    bool update_profile(int key_index, const std::string &name, AvatarType type, int art_id, int initials_color);
    bool remove(int key_index);  // false if it is the last remaining profile
    bool rename(int key_index, const std::string &name);
    bool set_image(int key_index, int image_index);  // sets Initials + colour
    bool set_pin(int key_index, const std::string &pin);  // "" removes it; false for an invalid PIN
    bool check_pin(int key_index, const std::string &pin) const;

 private:
    Profiles();
    void ensure_default();
    std::vector<Profile> list_;
    int selected_ = 0;
};

bool valid_pin(const std::string &pin);  // four digits
std::string pin_digest(const std::string &pin);
std::string pin_digest_salted(const std::string &salt, const std::string &pin);
std::string trim_profile_name(const std::string &name, size_t max_len = kMaxProfileName);
// The name of a per-profile value: the key itself for profile 0 (data from before profiles
// keeps working), "<index>/<key>" otherwise (CloudStream's "$currentAccount/key").
std::string scoped_key(int key_index, const std::string &key);
// Up to two initials for the avatar ("Living Room" -> "LR").
std::string initials(const std::string &name);

}  // namespace csweb::profiles
