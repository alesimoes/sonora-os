// SPDX-License-Identifier: GPL-3.0-or-later
// The control-thread half of LTC sync (ADR-0124 §4, §5, amendment of
// 2026-11-15).
//
// LtcSyncRunner turns the operator's settings (api/ltc_sync.h) into one
// running driver, LtcChaseDriver or LtcGenerator, over an LtcChannelTap's
// rings, and reads back the status the Sync window shows. It speaks to the
// engine through api::EngineControl only, as every driver does; it never
// runs on the audio thread and it allocates only in configure().
#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "sonora/api/engine_control.h"
#include "sonora/api/ltc_sync.h"
#include "sonora/ltc/ltc_sync.h"
#include "sonora/sync/ltc_channel_tap.h"

namespace sonora::sync {

// What the engine registered, fixed for the run.
struct LtcSyncFormat {
    std::uint32_t sample_rate = 48'000;
    std::uint32_t inputs = 0;   // in_1..in_<inputs>
    std::uint32_t outputs = 2;  // out_1..out_<outputs>
};

// The open session's timecode (model::Timecode, read by the caller so this
// module needs no model): its rate when LTC can carry it, its name for the
// operator either way, and the timecode of session frame 0 in samples.
struct LtcSessionTimecode {
    bool has_ltc_rate = true;
    api::LtcSyncRate rate = api::LtcSyncRate::Fps25;
    std::string rate_name = "25";
    std::int64_t origin = 0;
};

class LtcSyncRunner {
public:
    // Ticks with no good frame before the chase stops the transport, and
    // before a lock shows as free-wheel. Ticks, never a clock (ADR-0124 §4);
    // the caller ticks about every 10 ms, so a 25 fps frame spans about four.
    static constexpr std::uint32_t kSilenceTicks = 12;
    static constexpr std::uint32_t kFreeWheelTicks = 6;
    // A trouble the tap saw stays reported this many ticks (about a second),
    // so a reader polling the event sees a short one.
    static constexpr std::uint32_t kProblemHoldTicks = 100;

    LtcSyncRunner(api::EngineControl& engine, LtcChannelTap& tap, const LtcSyncFormat& format);
    ~LtcSyncRunner();
    LtcSyncRunner(const LtcSyncRunner&) = delete;
    LtcSyncRunner& operator=(const LtcSyncRunner&) = delete;

    // Checks the settings against the ports and the session's timecode,
    // then replaces the running driver. False, with `why` for the operator:
    // nothing changed.
    bool configure(const api::LtcSyncSettings& settings, const LtcSessionTimecode& timecode,
                   std::string& why);
    // Another session is open: nothing the last one heard or sent carries
    // over, and its timecode may differ. False, with `why`, when the
    // settings no longer fit it: the sync is then off.
    bool session_opened(const LtcSessionTimecode& timecode, std::string& why);
    // One control tick: drain the input ring or fill the output ring, act on
    // the transport, update the status.
    void tick();

    const api::LtcSyncSettings& settings() const { return settings_; }
    api::LtcSyncStatus status() const { return status_; }
    bool has_time() const { return has_time_; }
    const api::LtcSyncTime& time() const { return time_; }
    bool active() const { return settings_.mode != api::LtcSyncMode::Off; }
    // api::kLtc* bits: what the tap counted lately (absent input, input
    // overrun, output underrun while generating).
    std::uint32_t problems() const;
    // The chase's drift while recording (frames it left alone), for a test.
    std::uint64_t drift() const;

private:
    void stop();
    bool start(const api::LtcSyncSettings& settings, const LtcSessionTimecode& timecode,
               std::string& why);
    void tick_chase();
    void tick_generate();
    void follow_tap();

    api::EngineControl& engine_;
    LtcChannelTap& tap_;
    const LtcSyncFormat format_;
    api::LtcSyncSettings settings_;
    std::unique_ptr<ltc::LtcChaseDriver> chase_;
    std::unique_ptr<ltc::LtcGenerator> generator_;
    api::LtcSyncStatus status_ = api::LtcSyncStatus::Off;
    api::LtcSyncTime time_;
    bool has_time_ = false;
    std::uint32_t silent_ticks_ = 0;
    // The tap's counters as last read, and ticks left to report each trouble.
    std::uint64_t seen_missing_ = 0;
    std::uint64_t seen_overruns_ = 0;
    std::uint64_t seen_underruns_ = 0;
    std::uint32_t hold_absent_ = 0;
    std::uint32_t hold_overrun_ = 0;
    std::uint32_t hold_underrun_ = 0;
};

}  // namespace sonora::sync
