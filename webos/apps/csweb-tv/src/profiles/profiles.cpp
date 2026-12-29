// SPDX-License-Identifier: GPL-3.0-or-later
#include "profiles/profiles.hpp"

#include "core/sha256.hpp"

#include <algorithm>
#include <cctype>
#include <random>

namespace csweb::profiles {

namespace {

std::string clean_name(std::string name, size_t max_len = kMaxProfileName) {
    while (!name.empty() && std::isspace(static_cast<unsigned char>(name.back()))) name.pop_back();
    size_t start = 0;
    while (start < name.size() && std::isspace(static_cast<unsigned char>(name[start]))) start++;
    name.erase(0, start);
    if (name.size() > max_len) {
        name.resize(max_len);
        while (!name.empty() && (static_cast<unsigned char>(name.back()) & 0xC0) == 0x80) name.pop_back();
        if (!name.empty() && (static_cast<unsigned char>(name.back()) & 0x80)) name.pop_back();
    }
    return name;
}

std::string to_lower_ascii(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string make_salt() {
    static constexpr char kHex[] = "0123456789abcdef";
    std::random_device rd;
    std::mt19937_64 gen(rd());
    std::string out(16, '0');
    for (char &c : out) c = kHex[gen() & 0x0f];
    return out;
}

}  // namespace

std::string trim_profile_name(const std::string &name, size_t max_len) { return clean_name(name, max_len); }

Profiles::Profiles() { ensure_default(); }

void Profiles::ensure_default() {
    if (list_.empty()) {
        list_.push_back(Profile{0, "Default", AvatarType::Initials, 1, 0, 0, {}, {}});
    }
    std::stable_sort(list_.begin(), list_.end(),
                     [](const Profile &a, const Profile &b) { return (a.key_index == 0) > (b.key_index == 0); });
}

Profiles Profiles::from_json(const nlohmann::json &j) {
    Profiles p;
    p.list_.clear();
    if (j.is_object() && j.contains("profiles") && j["profiles"].is_array()) {
        for (const auto &e : j["profiles"]) {
            if (!e.is_object() || !e.contains("keyIndex") || !e["keyIndex"].is_number_integer()) continue;
            Profile pr;
            pr.key_index = e["keyIndex"].get<int>();
            if (pr.key_index < 0 || p.find(pr.key_index) != nullptr) continue;
            // Preserve existing saved names (up to 40 chars on legacy) while trimming whitespace.
            pr.name = clean_name(e.value("name", ""), 40);
            if (pr.name.empty()) pr.name = pr.key_index == 0 ? "Default" : "Profile " + std::to_string(pr.key_index);

            const std::string atype = e.value("avatarType", "");
            pr.avatar_type = (atype == "art") ? AvatarType::Art : AvatarType::Initials;
            const int art = e.contains("artId") && e["artId"].is_number_integer() ? e["artId"].get<int>() : 1;
            pr.art_id = std::clamp(art, 1, kArtCount);

            // Migration: read new initialsColor if present, else map legacy imageIndex directly.
            int col = e.contains("initialsColor") && e["initialsColor"].is_number_integer()
                          ? e["initialsColor"].get<int>()
                          : (e.contains("imageIndex") && e["imageIndex"].is_number_integer()
                                 ? e["imageIndex"].get<int>()
                                 : 0);
            if (col < 0 || col >= kAvatarColours) col = 0;
            pr.initials_color = col;
            pr.image_index = col;

            // Migration: support new pin:{enabled,hash,salt} object OR legacy pinHash string.
            if (e.contains("pin") && e["pin"].is_object()) {
                const auto &pj = e["pin"];
                if (pj.value("enabled", false)) {
                    pr.pin_hash = pj.value("hash", "");
                    pr.pin_salt = pj.value("salt", "");
                    if (pr.pin_hash.size() != 64) {
                        pr.pin_hash.clear();
                        pr.pin_salt.clear();
                    }
                }
            } else {
                pr.pin_hash = e.value("pinHash", "");
                pr.pin_salt.clear();
                if (pr.pin_hash.size() != 64) pr.pin_hash.clear();
            }
            p.list_.push_back(std::move(pr));
        }
    }
    p.ensure_default();
    const int sel = j.is_object() && j.contains("selected") && j["selected"].is_number_integer() ? j["selected"].get<int>() : 0;
    p.selected_ = p.find(sel) != nullptr ? sel : p.list_.front().key_index;
    return p;
}

nlohmann::json Profiles::to_json() const {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto &p : list_) {
        nlohmann::json e = {
            {"keyIndex", p.key_index},
            {"name", p.name},
            {"avatarType", p.avatar_type == AvatarType::Art ? "art" : "initials"},
            {"artId", p.art_id},
            {"initialsColor", p.initials_color},
            {"imageIndex", p.initials_color},
        };
        if (p.locked()) {
            e["pin"] = {{"enabled", true}, {"hash", p.pin_hash}, {"salt", p.pin_salt}};
            if (p.pin_salt.empty()) e["pinHash"] = p.pin_hash;
        } else {
            e["pin"] = {{"enabled", false}, {"hash", ""}, {"salt", ""}};
        }
        arr.push_back(std::move(e));
    }
    return {{"profiles", arr}, {"selected", selected_}};
}

const Profile *Profiles::find(int key_index) const {
    for (const auto &p : list_) {
        if (p.key_index == key_index) return &p;
    }
    return nullptr;
}

const Profile &Profiles::current() const {
    const Profile *p = find(selected_);
    return p != nullptr ? *p : list_.front();
}

bool Profiles::select(int key_index) {
    if (find(key_index) == nullptr) return false;
    selected_ = key_index;
    return true;
}

bool Profiles::name_taken(const std::string &name, int exclude_key) const {
    const std::string target = to_lower_ascii(clean_name(name));
    if (target.empty()) return false;
    for (const auto &p : list_) {
        if (p.key_index == exclude_key) continue;
        if (to_lower_ascii(clean_name(p.name, 40)) == target) return true;
    }
    return false;
}

Profile &Profiles::add(const std::string &name) {
    int next = 0;
    for (const auto &p : list_) next = std::max(next, p.key_index);
    Profile p;
    p.key_index = next + 1;
    p.name = clean_name(name);
    if (p.name.empty()) p.name = "Profile " + std::to_string(p.key_index);
    p.avatar_type = AvatarType::Initials;
    p.art_id = 1;
    p.initials_color = p.key_index % kAvatarColours;
    p.image_index = p.initials_color;
    list_.push_back(std::move(p));
    return list_.back();
}

Profile &Profiles::add_configured(const std::string &name, AvatarType type, int art_id, int initials_color,
                                  const std::string &pin) {
    Profile &p = add(name);
    p.avatar_type = type;
    p.art_id = std::clamp(art_id, 1, kArtCount);
    p.initials_color = (initials_color >= 0 && initials_color < kAvatarColours) ? initials_color : 0;
    p.image_index = p.initials_color;
    if (valid_pin(pin)) {
        p.pin_salt = make_salt();
        p.pin_hash = pin_digest_salted(p.pin_salt, pin);
    }
    return p;
}

bool Profiles::update_profile(int key_index, const std::string &name, AvatarType type, int art_id, int initials_color) {
    const std::string n = clean_name(name);
    if (n.empty()) return false;
    for (auto &p : list_) {
        if (p.key_index != key_index) continue;
        p.name = n;
        p.avatar_type = type;
        p.art_id = std::clamp(art_id, 1, kArtCount);
        p.initials_color = (initials_color >= 0 && initials_color < kAvatarColours) ? initials_color : 0;
        p.image_index = p.initials_color;
        return true;
    }
    return false;
}

bool Profiles::remove(int key_index) {
    if (list_.size() <= 1) return false;  // never delete the last remaining profile
    const auto it = std::find_if(list_.begin(), list_.end(), [&](const Profile &p) { return p.key_index == key_index; });
    if (it == list_.end()) return false;
    list_.erase(it);
    if (selected_ == key_index && !list_.empty()) selected_ = list_.front().key_index;
    return true;
}

bool Profiles::set_image(int key_index, int image_index) {
    if (image_index < 0 || image_index >= kAvatarColours) return false;
    for (auto &p : list_) {
        if (p.key_index == key_index) {
            p.avatar_type = AvatarType::Initials;
            p.initials_color = image_index;
            p.image_index = image_index;
            return true;
        }
    }
    return false;
}

bool Profiles::rename(int key_index, const std::string &name) {
    const std::string n = clean_name(name);
    if (n.empty()) return false;
    for (auto &p : list_) {
        if (p.key_index != key_index) continue;
        p.name = n;
        return true;
    }
    return false;
}

bool Profiles::set_pin(int key_index, const std::string &pin) {
    if (!pin.empty() && !valid_pin(pin)) return false;
    for (auto &p : list_) {
        if (p.key_index != key_index) continue;
        if (pin.empty()) {
            p.pin_hash.clear();
            p.pin_salt.clear();
        } else {
            p.pin_salt = make_salt();
            p.pin_hash = pin_digest_salted(p.pin_salt, pin);
        }
        return true;
    }
    return false;
}

bool Profiles::check_pin(int key_index, const std::string &pin) const {
    const Profile *p = find(key_index);
    if (p == nullptr) return false;
    if (!p->locked()) return true;
    if (!valid_pin(pin)) return false;
    if (p->pin_salt.empty()) return pin_digest(pin) == p->pin_hash;  // migrated legacy PIN
    return pin_digest_salted(p->pin_salt, pin) == p->pin_hash;
}

bool valid_pin(const std::string &pin) {
    return pin.size() == 4 && std::all_of(pin.begin(), pin.end(), [](unsigned char c) { return c >= '0' && c <= '9'; });
}

std::string pin_digest(const std::string &pin) { return core::Sha256::hex("csweb-profile-pin:" + pin); }

std::string pin_digest_salted(const std::string &salt, const std::string &pin) {
    return core::Sha256::hex("csweb-pin:" + salt + ":" + pin);
}

std::string scoped_key(int key_index, const std::string &key) {
    return key_index == 0 ? key : std::to_string(key_index) + "/" + key;
}

std::string initials(const std::string &name) {
    std::string out;
    bool start = true;
    for (size_t i = 0; i < name.size() && out.size() < 2; i++) {
        const unsigned char c = static_cast<unsigned char>(name[i]);
        if (std::isspace(c)) {
            start = true;
            continue;
        }
        if (start && c < 0x80 && std::isalnum(c)) out += static_cast<char>(std::toupper(c));
        start = false;
    }
    return out.empty() ? "?" : out;
}

}  // namespace csweb::profiles
