// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/sync/ltc_sync_runner.h"

#include <utility>

namespace sonora::sync {
namespace {

// The two enums spell the same four rates in the same order: the wire's is
// the contract, the codec's is the driver's.
static_assert(static_cast<int>(api::LtcSyncRate::Fps24) == static_cast<int>(ltc::LtcRate::Fps24) &&
                  static_cast<int>(api::LtcSyncRate::Fps25) == static_cast<int>(ltc::LtcRate::Fps25) &&
                  static_cast<int>(api::LtcSyncRate::Fps2997Drop) ==
                      static_cast<int>(ltc::LtcRate::Fps2997Drop) &&
                  static_cast<int>(api::LtcSyncRate::Fps30) == static_cast<int>(ltc::LtcRate::Fps30),
              "api::LtcSyncRate and ltc::LtcRate must agree");

ltc::LtcRate codec_rate(api::LtcSyncRate rate) { return static_cast<ltc::LtcRate>(rate); }

api::LtcSyncTime wire_time(const ltc::LtcTime& t) {
    api::LtcSyncTime out;
    out.h = t.h;
    out.m = t.m;
    out.s = t.s;
    out.frame = t.frame;
    return out;
}

}  // namespace

LtcSyncRunner::LtcSyncRunner(api::EngineControl& engine, LtcChannelTap& tap,
                             const LtcSyncFormat& format)
    : engine_(engine), tap_(tap), format_(format) {}

LtcSyncRunner::~LtcSyncRunner() { stop(); }

void LtcSyncRunner::stop() {
    tap_.set_input(LtcChannelTap::kNone);
    tap_.set_output(LtcChannelTap::kNone);
    chase_.reset();
    generator_.reset();
    settings_ = api::LtcSyncSettings{};
    status_ = api::LtcSyncStatus::Off;
    has_time_ = false;
    silent_ticks_ = 0;
    // What the tap counted before this run is not this run's trouble.
    seen_missing_ = tap_.missing_input();
    seen_overruns_ = tap_.rings().overruns();
    seen_underruns_ = tap_.rings().underruns();
    hold_absent_ = hold_overrun_ = hold_underrun_ = 0;
}

bool LtcSyncRunner::configure(const api::LtcSyncSettings& settings,
                              const LtcSessionTimecode& timecode, std::string& why) {
    const api::LtcSyncRate* session_rate = timecode.has_ltc_rate ? &timecode.rate : nullptr;
    if (!api::check_ltc_sync(settings, format_.inputs, format_.outputs, session_rate,
                             timecode.rate_name, why)) {
        return false;
    }
    return start(settings, timecode, why);
}

bool LtcSyncRunner::session_opened(const LtcSessionTimecode& timecode, std::string& why) {
    if (!active()) return true;
    // A fresh driver, even with the same settings: no lock, no partial frame.
    const api::LtcSyncSettings keep = settings_;
    if (configure(keep, timecode, why)) return true;
    stop();
    return false;
}

bool LtcSyncRunner::start(const api::LtcSyncSettings& settings, const LtcSessionTimecode& timecode,
                          std::string& why) {
    if (settings.mode == api::LtcSyncMode::Off) {
        stop();
        return true;
    }

    ltc::LtcConfig config;
    config.sample_rate = format_.sample_rate;
    config.rate = codec_rate(settings.rate);
    config.silence_ticks = kSilenceTicks;
    // Timecode sample = session frame + origin (model::Timecode), and the
    // drivers want session sample = timecode sample + offset.
    config.offset_samples = -timecode.origin;
    if (settings.mode == api::LtcSyncMode::Chase) {
        config.mode = ltc::LtcMode::Chase;
        auto driver = std::make_unique<ltc::LtcChaseDriver>(engine_, tap_.rings().source(), config);
        if (!driver->start(config.rate, why)) return false;
        stop();
        // Samples of the channel chased before must not reach this decoder.
        tap_.rings().discard_input();
        chase_ = std::move(driver);
        status_ = api::LtcSyncStatus::NoSignal;
        tap_.set_input(static_cast<int32_t>(settings.input - 1));
    } else {
        config.mode = ltc::LtcMode::Generate;
        // The callback plays what the generator wrote once a cushion is
        // queued, so the timecode written leads the playhead by that much
        // and leaves the output in step with it (unmeasured: ADR-0124,
        // amendment of 2026-11-15).
        config.offset_samples -= static_cast<std::int64_t>(tap_.cushion());
        auto driver = std::make_unique<ltc::LtcGenerator>(engine_, tap_.rings().sink(), config);
        if (!driver->start(config.rate, why)) return false;
        stop();
        generator_ = std::move(driver);
        status_ = api::LtcSyncStatus::Idle;
        tap_.set_output(static_cast<int32_t>(settings.output - 1));
    }
    settings_ = settings;
    return true;
}

void LtcSyncRunner::tick() {
    if (chase_) tick_chase();
    if (generator_) tick_generate();
    follow_tap();
}

void LtcSyncRunner::follow_tap() {
    const auto count_down = [](std::uint32_t& hold) {
        if (hold > 0) --hold;
    };
    count_down(hold_absent_);
    count_down(hold_overrun_);
    count_down(hold_underrun_);
    const std::uint64_t missing = tap_.missing_input();
    const std::uint64_t overruns = tap_.rings().overruns();
    const std::uint64_t underruns = tap_.rings().underruns();
    if (chase_ && missing != seen_missing_) hold_absent_ = kProblemHoldTicks;
    if (chase_ && overruns != seen_overruns_) hold_overrun_ = kProblemHoldTicks;
    // The ring also runs dry when the transport stops; only while LTC is
    // going out is that a dropout.
    if (generator_ && underruns != seen_underruns_ && status_ == api::LtcSyncStatus::Generating) {
        hold_underrun_ = kProblemHoldTicks;
    }
    seen_missing_ = missing;
    seen_overruns_ = overruns;
    seen_underruns_ = underruns;
}

std::uint32_t LtcSyncRunner::problems() const {
    return (hold_absent_ > 0 ? api::kLtcInputAbsent : 0u) |
           (hold_overrun_ > 0 ? api::kLtcInputOverrun : 0u) |
           (hold_underrun_ > 0 ? api::kLtcOutputUnderrun : 0u);
}

void LtcSyncRunner::tick_chase() {
    const std::uint64_t before = chase_->good_frames();
    chase_->tick();
    const bool heard = chase_->good_frames() != before;
    if (chase_->has_time()) {
        time_ = wire_time(chase_->last_time());
        has_time_ = true;
    }
    if (heard) {
        silent_ticks_ = 0;
        status_ = chase_->chase().locked() ? api::LtcSyncStatus::Locked
                                           : api::LtcSyncStatus::Searching;
        return;
    }
    if (silent_ticks_ < kSilenceTicks) ++silent_ticks_;
    if (chase_->chase().locked()) {
        // The chase keeps its lock until its own silence budget runs out.
        if (silent_ticks_ >= kFreeWheelTicks) status_ = api::LtcSyncStatus::FreeWheel;
        return;
    }
    if (silent_ticks_ >= kSilenceTicks) status_ = api::LtcSyncStatus::NoSignal;
}

void LtcSyncRunner::tick_generate() {
    generator_->tick();
    if (generator_->rolling()) {
        status_ = api::LtcSyncStatus::Generating;
        time_ = wire_time(generator_->next_time());
        has_time_ = true;
    } else {
        status_ = api::LtcSyncStatus::Idle;
    }
}

std::uint64_t LtcSyncRunner::drift() const { return chase_ ? chase_->chase().drift() : 0; }

}  // namespace sonora::sync
