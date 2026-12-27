// SPDX-License-Identifier: GPL-3.0-or-later
#include "mix_balance_bounce_host.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <utility>
#include <vector>

#include "control_adapter.h"
#include "shell_model.h"
#include "sonora/api/bounce.h"

namespace sonora::ui {

namespace {

using ui_mix_balance::BounceTrackRenderer;
using ui_mix_balance::TrackRenderer;

constexpr std::size_t kMaxRemembered = 1024;

// What the window owns: the renderer is shared with the host only weakly, so
// the host stops calling it the moment the window lets it go.
class OwnedRenderer final : public TrackRenderer {
public:
    explicit OwnedRenderer(std::shared_ptr<BounceTrackRenderer> r) : r_(std::move(r)) {}
    bool start(const std::vector<std::string>& ids, std::string& error) override { return r_->start(ids, error); }
    Status poll(std::map<std::string, std::string>& files, std::string& error) override {
        return r_->poll(files, error);
    }
    void cancel() override { r_->cancel(); }
    void progress(int& done, int& total) const override { r_->progress(done, total); }

private:
    std::shared_ptr<BounceTrackRenderer> r_;
};

}  // namespace

MixBalanceBounceHost::MixBalanceBounceHost(ControlAdapter& engine, ShellModel& shell,
                                           std::function<std::string()> session_folder)
    : engine_(engine), shell_(shell), session_folder_(std::move(session_folder)) {
    engine_.setBounceClaim([this](const api::EngineEvent& e) {
        const auto r = active_.lock();
        return r && r->on_bounce(static_cast<api::BounceState>(e.flags), e.text);
    });
    shell_.setReplyHook("mix.bounce", [this](const CommandOutcome& o) {
        if (const auto r = active_.lock()) r->on_reply(o.seq, o.result == DispatchResult::Ok, o.message);
    });
    shell_.setBounceReplyOwner([this](std::uint64_t seq) { return sent_.erase(seq) != 0; });
}

MixBalanceBounceHost::~MixBalanceBounceHost() {
    shell_.setBounceReplyOwner({});
    shell_.clearReplyHook("mix.bounce");
    engine_.setBounceClaim({});
}

ui_mix_balance::BounceLink MixBalanceBounceHost::link() {
    const auto remember = [this](std::uint64_t seq) {
        sent_.insert(seq);
        if (sent_.size() > kMaxRemembered) sent_.erase(sent_.begin());
    };
    ui_mix_balance::BounceLink l;
    l.send = [this, remember](const std::string& argument, std::uint64_t& seq, std::string&) {
        CommandContext ctx;
        ctx.argument = argument;
        seq = engine_.send("mix.bounce", ctx);
        remember(seq);
        return true;
    };
    l.cancel = [this, remember] { remember(engine_.send("mix.bounce_cancel", CommandContext{})); };
    l.session_folder = session_folder_;
    l.export_running = [this] { return shell_.bounceRunning(); };
    return l;
}

bool MixBalanceBounceHost::rendering(std::string& why) const {
    const auto r = active_.lock();
    if (!r || !r->busy()) return false;
    why = "Another window is rendering through the engine; try again when it has finished.";
    return true;
}

std::unique_ptr<TrackRenderer> MixBalanceBounceHost::make(std::string& why) {
    if (rendering(why)) return nullptr;
    const auto& caps = engine_.info().capabilities;
    if (std::find(caps.begin(), caps.end(), api::kCapabilityBouncePreFader) == caps.end()) {
        why = "This engine cannot render a track before its fader, so Mix Balance cannot measure the tracks; "
              "update the engine.";
        return nullptr;
    }
    return own(link());
}

std::unique_ptr<TrackRenderer> MixBalanceBounceHost::own(ui_mix_balance::BounceLink l) {
    auto r = std::make_shared<BounceTrackRenderer>(std::move(l));
    active_ = r;
    return std::make_unique<OwnedRenderer>(std::move(r));
}

std::unique_ptr<TrackRenderer> MixBalanceBounceHost::make_bus(std::string& why) {
    if (rendering(why)) return nullptr;
    const auto& caps = engine_.info().capabilities;
    if (std::find(caps.begin(), caps.end(), api::kCapabilityBounceSource) == caps.end()) {
        why = "This engine cannot render one bus on its own; update the engine.";
        return nullptr;
    }
    ui_mix_balance::BounceLink l = link();
    l.argument = [](const std::string& bus_id) {
        api::BounceOptions o;
        o.source.kind = api::BounceSourceKind::Output;
        o.source.ids = {static_cast<std::uint64_t>(std::strtoull(bus_id.c_str(), nullptr, 10))};
        // Float, undithered, at the session's rate: the analyser measures the
        // signal and wants 48 kHz, the session's.
        o.file = api::BounceFile::Wav;
        o.format = api::BounceFormat::Float32;
        o.dither = api::BounceDither::None;
        o.name = "Guitar Rebuild " + bus_id;
        return api::format_bounce_argument(o);
    };
    return own(std::move(l));
}

std::unique_ptr<TrackRenderer> MixBalanceBounceHost::make_before(std::string& why) {
    if (rendering(why)) return nullptr;
    const auto& caps = engine_.info().capabilities;
    if (std::find(caps.begin(), caps.end(), api::kCapabilityBounceBeforeInsert) == caps.end()) {
        why = "This engine cannot render the mix before a plug-in of the Master; update the engine.";
        return nullptr;
    }
    ui_mix_balance::BounceLink l = link();
    l.argument = [](const std::string& insert_id) {
        api::BounceOptions o;
        o.before_insert = static_cast<std::uint64_t>(std::strtoull(insert_id.c_str(), nullptr, 10));
        // Float, undithered: the analyser wants the overs the console will get.
        o.file = api::BounceFile::Wav;
        o.format = api::BounceFormat::Float32;
        o.dither = api::BounceDither::None;
        o.name = "AS Mastering analysis";
        return api::format_bounce_argument(o);
    };
    return own(std::move(l));
}

}  // namespace sonora::ui
