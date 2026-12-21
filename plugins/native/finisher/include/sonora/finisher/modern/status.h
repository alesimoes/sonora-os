// SPDX-License-Identifier: GPL-3.0-or-later
//
// The read-only status block of an AS Track Finisher (ADR-0356 section 15,
// plan finisher.role_rack C1): what the audio thread publishes per path
// (level, ECO, gated off, latency), the total latency, the active role and
// the Learn state, for the editor's meters and the finisher.status command.
//
// The audio thread fills back(), then publish(); the control thread calls
// read(). A triple buffer with one atomic index, not a seqlock: a seqlock
// copies non-atomic data while it may be written, which is a data race by
// the language's rules and a TSan finding. Neither side ever waits; the
// reader always gets a whole snapshot, the latest one published. One writer
// and one reader: the engine's control thread owns read().
//
// Classic never publishes paths: its snapshot says engine Classic with
// path_count 0, which is the default, so a Classic instance needs no code.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <type_traits>

#include "sonora/finisher/modern/paths.h"
#include "sonora/rt.h"

namespace sonora::finisher::modern {

enum class StatusEngine : std::uint8_t { Classic, Modern };
enum class LearnState : std::uint8_t { Idle, Running, Applied, Failed };

inline constexpr float kStatusFloorDb = -120.0f;
inline constexpr std::size_t kStatusIdChars = 32;   // path and role ids, NUL included

struct PathStatus {
    std::array<char, kStatusIdChars> id{};
    float peak_db = kStatusFloorDb;
    float rms_db = kStatusFloorDb;
    std::uint32_t latency_samples = 0;
    bool eco = false;
    // Over its CPU class without an eco variant (ADR-0011 3.5): the path is
    // built but not run, and the operator must see that it is silent.
    bool gated_off = false;
};

struct StatusSnapshot {
    StatusEngine engine = StatusEngine::Classic;
    LearnState learn = LearnState::Idle;
    std::uint32_t path_count = 0;
    std::uint32_t total_latency_samples = 0;
    std::array<char, kStatusIdChars> role{};   // empty: no role
    std::array<PathStatus, kMaxPaths> paths{};
    std::uint64_t serial = 0;                  // set by publish()
};

static_assert(std::is_trivially_copyable<StatusSnapshot>::value,
              "the audio thread copies a snapshot without allocating");

// Writes a NUL-terminated id, truncated to the field: no allocation.
inline void set_status_id(std::array<char, kStatusIdChars>& field, const char* text) noexcept SONORA_RT {
    std::size_t i = 0;
    for (; text != nullptr && text[i] != '\0' && i + 1 < field.size(); ++i) field[i] = text[i];
    for (; i < field.size(); ++i) field[i] = '\0';
}

class StatusChannel {
public:
    StatusChannel() noexcept = default;
    StatusChannel(const StatusChannel&) = delete;
    StatusChannel& operator=(const StatusChannel&) = delete;

    // Audio thread: the slot to fill. Its content is the snapshot published
    // two publishes ago (or default), so fill every field that matters.
    StatusSnapshot& back() noexcept SONORA_RT { return slots_[back_]; }

    void publish() noexcept SONORA_RT {
        slots_[back_].serial = ++serial_;
        back_ = static_cast<std::uint8_t>(
            middle_.exchange(static_cast<std::uint8_t>(back_ | kFresh), std::memory_order_acq_rel) & kIndex);
    }

    // Control thread: copies the latest published snapshot into `out`; true
    // when it is newer than the one the previous read() returned.
    bool read(StatusSnapshot& out) noexcept {
        bool fresh = false;
        if ((middle_.load(std::memory_order_acquire) & kFresh) != 0) {
            front_ = static_cast<std::uint8_t>(middle_.exchange(front_, std::memory_order_acq_rel) & kIndex);
            fresh = true;
        }
        out = slots_[front_];
        return fresh;
    }

private:
    static constexpr std::uint8_t kIndex = 0x3;
    static constexpr std::uint8_t kFresh = 0x4;

    std::array<StatusSnapshot, 3> slots_{};
    std::uint8_t back_ = 0;    // audio thread only
    std::uint64_t serial_ = 0; // audio thread only
    std::uint8_t front_ = 1;   // control thread only
    std::atomic<std::uint8_t> middle_{2};
    static_assert(std::atomic<std::uint8_t>::is_always_lock_free, "no lock on the audio thread");
};

}  // namespace sonora::finisher::modern
