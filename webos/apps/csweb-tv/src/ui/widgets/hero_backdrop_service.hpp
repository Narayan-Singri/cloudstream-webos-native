// SPDX-License-Identifier: GPL-3.0-or-later
//
// Shared hero backdrop state machine and 3-slot (prev, current, next) sharp + blurred cache.
// Guarantees atomic commit of sharp + blurred layers (fixing stale glass tints and blank dark
// hero frames), monotonic request tokens, 3s decode timeout, and a 500ms self-healing watchdog.
#pragma once

#include "ui/widgets/glass.hpp"

#include "wnk/render/renderer.hpp"
#include "wnk/ui/view.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace csweb::ui {

class HeroBackdropService {
 public:
    static HeroBackdropService &shared();

    enum class SlotState { Empty, Loading, Ready, Failed };

    struct Committed {
        uint64_t token = 0;
        std::string url;
        std::shared_ptr<const wnk::image::ImageRGBA> sharp;
        std::shared_ptr<const glass::Blurred> blur;
    };

    using CommitFn = std::function<void(const Committed &c, bool animate)>;
    using FailedFn = std::function<void(const std::string &url)>;

    // Sets the active hero target URL and optional neighbor URLs to prefetch/keep in the 3-slot cache.
    // Returns the monotonic request token for this request.
    uint64_t set_target(const std::string &url, const std::vector<std::string> &keep_urls, double now_ms,
                        CommitFn on_commit = {}, FailedFn on_failed = {});

    void prefetch(const std::string &url, double now_ms);

    // Must be called from UI update/tick to check 3s timeouts, atomic sharp+blur readiness, and 500ms watchdog.
    void tick(double now_ms);

    // Self-healing invariant check (called ~500ms after commit, on return to p=0, on resume, on carousel change).
    void check_invariant(double now_ms, const char *reason);

    const Committed &committed() const { return committed_; }
    const std::string &target_url() const { return target_url_; }
    bool is_settled() const { return settled_; }

 private:
    struct Slot {
        std::string url;
        SlotState state = SlotState::Empty;
        wnk::image::ImageTicket ticket = 0;
        double load_start_ms = 0.0;
        std::shared_ptr<const wnk::image::ImageRGBA> sharp;
        std::unique_ptr<glass::BlurSource> blur_src;
        std::shared_ptr<const glass::Blurred> blur;
    };

    HeroBackdropService() = default;
    Slot &ensure_slot(const std::string &url, double now_ms);
    void release_unused_except(const std::vector<std::string> &keep_urls);
    void try_commit(double now_ms);

    uint64_t token_ = 0;
    std::string target_url_;
    std::vector<std::string> keep_urls_;
    bool settled_ = true;
    double commit_ms_ = 0.0;
    bool watchdog_pending_ = false;

    CommitFn on_commit_;
    FailedFn on_failed_;

    Committed committed_;
    std::map<std::string, Slot> slots_;
    wnk::async::Lifetime life_;
};

// Reusable full-screen pre-blurred background view (used by Profile Selection and Create/Edit Profile).
// Draws the current hero's pre-blurred backdrop (or a neutral dark fallback if no hero has loaded yet)
// and publishes it to glass::publish() so NAV GLASS / CLEAR-HISTORY / POPUP STYLE surfaces match Home.
class SharedBlurredBackdropView : public wnk::ui::View {
 public:
    SharedBlurredBackdropView();
    ~SharedBlurredBackdropView() override;

 protected:
    void update(wnk::ui::Ui &ui, float dt) override;
    void draw(wnk::ui::Ui &ui) override;

 private:
    wnk::render::Renderer *renderer_ = nullptr;
    wnk::render::TextureId tex_ = wnk::render::kNoTexture;
    uint64_t tex_blur_id_ = 0;
    std::shared_ptr<const glass::Blurred> blur_img_;
};

}  // namespace csweb::ui
