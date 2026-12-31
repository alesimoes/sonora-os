// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/balance_commands.h"

#include <algorithm>
#include <cstdint>
#include <limits>

#include "sonora/balance_analyser.h"
#include "sonora/balance_tap.h"
#include "sonora/command.h"
#include "sonora/transport.h"

namespace sonora {

namespace {

constexpr uint64_t kPeriodNs = 1'000'000'000ull / api::kBalanceEventsPerSecond;

// A mix entry outlives its strip (model::MixState), and a solo left on one
// that is gone mutes nothing: only strips the document has count.
bool any_solo(const model::Snapshot& doc) {
    if (!doc.edit) return false;
    for (const model::TrackMix& m : doc.mix.tracks) {
        if (!m.solo) continue;
        for (const auto& t : doc.edit->tracks) {
            if (t && t->id == m.track) return true;
        }
    }
    for (const model::BusMix& m : doc.mix.buses) {
        if (!m.solo) continue;
        for (const model::Bus& b : doc.edit->buses) {
            if (b.id == m.bus) return true;
        }
    }
    return false;
}

}  // namespace

BalanceService::BalanceService(BalanceTap& tap, const Transport& transport, uint32_t sample_rate)
    : tap_(tap), transport_(transport), sample_rate_(sample_rate) {}

BalanceService::~BalanceService() { disable(); }

bool BalanceService::set_enabled(bool on, std::string& why) {
    if (!on) {
        disable();
        return true;
    }
    if (!analyser_) analyser_ = std::make_unique<BalanceAnalyser>(tap_, sample_rate_);
    if (!analyser_->usable()) {
        why = "the reference view needs a session of 44.1 kHz or more, not " +
              std::to_string(sample_rate_) + " Hz";
        return false;
    }
    if (!enabled_) sent_ = false;
    enabled_ = true;
    analyser_->start();
    tap_.set_enabled(true);
    return true;
}

void BalanceService::disable() {
    if (!enabled_) return;
    enabled_ = false;
    tap_.set_enabled(false);
    analyser_->stop();
}

void BalanceService::reset() {
    if (analyser_) analyser_->reset();
    // The view shows the averages emptied at once, not a period later.
    sent_ = false;
}

void BalanceService::follow(const model::Snapshot& doc) {
    if (doc.settings.session_id != session_id_) {
        session_id_ = doc.settings.session_id;
        reset();
    }
    soloed_ = any_solo(doc);
}

api::BalanceState BalanceService::state() const {
    switch (transport_.state()) {
        case TransportState::Recording: return api::BalanceState::PausedRecording;
        case TransportState::Stopped: return api::BalanceState::Stopped;
        case TransportState::Rolling: break;
    }
    return soloed_ ? api::BalanceState::PausedSolo : api::BalanceState::Running;
}

bool BalanceService::due(uint64_t now_ns, api::BalanceSpectra& out) {
    if (!enabled_ || (sent_ && now_ns - sent_ns_ < kPeriodNs)) return false;
    sent_ = true;
    sent_ns_ = now_ns;
    const BalanceAnalyser::Averages a = analyser_->averages();
    out = api::BalanceSpectra{};
    out.generation = a.generation;
    out.frames = a.windows;
    out.state = state();
    out.dropped_blocks = static_cast<uint32_t>(
        std::min<uint64_t>(a.dropped, std::numeric_limits<uint32_t>::max()));
    out.master = a.power[0];
    return true;
}

void install_balance_commands(CommandRegistry& reg, BalanceService& service) {
    reg.install(api::kCommandBalanceAnalysisSet,
                [&service](const CommandContext& ctx, std::string& why) {
                    api::SetBalanceAnalysis set;
                    if (!api::decode_balance_analysis(ctx.argument, set, why)) return false;
                    return service.set_enabled(set.enabled, why);
                });
    reg.install(api::kCommandBalanceAnalysisReset,
                [&service](const CommandContext& ctx, std::string& why) {
                    if (!ctx.argument.empty()) {
                        why = "balance.analysis.reset takes no argument";
                        return false;
                    }
                    service.reset();
                    return true;
                });
}

}  // namespace sonora
