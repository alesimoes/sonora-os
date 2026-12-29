// SPDX-License-Identifier: GPL-3.0-or-later
//
// A held measurement across threads and in the plugin state: in from a state
// load, out to a state save, a sequence-locked array of the thousandths of a
// dB it is kept at (finisher/hold.h). One writer, any reader, no lock.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <string>

#include "sonora/finisher/hold.h"
#include "sonora/rt.h"

namespace sonora::native {

class HoldSlot {
public:
    static constexpr std::size_t kValues = 2 * finisher::kBands + 2;
    using Values = std::array<std::int32_t, kValues>;

    // present false: nothing held.
    void write(const finisher::HoldMeasurement* m) noexcept SONORA_RT {
        Values v{};
        if (m != nullptr) v = pack(*m);
        seq_.fetch_add(1, std::memory_order_acq_rel);
        present_.store(m != nullptr, std::memory_order_relaxed);
        for (std::size_t i = 0; i < kValues; ++i) values_[i].store(v[i], std::memory_order_relaxed);
        seq_.fetch_add(1, std::memory_order_release);
    }
    // False when a write is under way: try later.
    bool read(finisher::HoldMeasurement& m, bool& present) const noexcept SONORA_RT {
        const std::uint32_t before = seq_.load(std::memory_order_acquire);
        if ((before & 1u) != 0) return false;
        present = present_.load(std::memory_order_relaxed);
        Values v{};
        for (std::size_t i = 0; i < kValues; ++i) v[i] = values_[i].load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (seq_.load(std::memory_order_relaxed) != before) return false;
        for (std::uint32_t b = 0; b < finisher::kBands; ++b) {
            m.mid[b] = finisher::hold_power(v[b]);
            m.side[b] = finisher::hold_power(v[finisher::kBands + b]);
        }
        m.left = finisher::hold_power(v[2 * finisher::kBands]);
        m.right = finisher::hold_power(v[2 * finisher::kBands + 1]);
        return true;
    }
    std::uint32_t generation() const noexcept SONORA_RT { return seq_.load(std::memory_order_acquire); }

    // Integers only: no locale's decimal comma can change what is read.
    static std::string text(const finisher::HoldMeasurement& m) {
        std::string s = "finisher-hold 1";
        for (std::int32_t v : pack(m)) s += " " + std::to_string(v);
        return s;
    }
    static bool parse(const std::string& s, finisher::HoldMeasurement& m, std::string& error) {
        static const std::string tag = "finisher-hold 1";
        error = "not a Finisher analysis";
        if (s.compare(0, tag.size(), tag) != 0) return false;
        const char* at = s.c_str() + tag.size();
        Values v{};
        for (std::int32_t& out : v) {
            char* end = nullptr;
            const long x = std::strtol(at, &end, 10);
            if (end == at || x < -400000 || x > 400000) return false;
            out = static_cast<std::int32_t>(x);
            at = end;
        }
        if (*at != '\0') return false;
        for (std::uint32_t b = 0; b < finisher::kBands; ++b) {
            m.mid[b] = finisher::hold_power(v[b]);
            m.side[b] = finisher::hold_power(v[finisher::kBands + b]);
        }
        m.left = finisher::hold_power(v[2 * finisher::kBands]);
        m.right = finisher::hold_power(v[2 * finisher::kBands + 1]);
        error.clear();
        return true;
    }

private:
    static Values pack(const finisher::HoldMeasurement& m) noexcept SONORA_RT {
        Values v{};
        for (std::uint32_t b = 0; b < finisher::kBands; ++b) {
            v[b] = finisher::hold_millis(m.mid[b]);
            v[finisher::kBands + b] = finisher::hold_millis(m.side[b]);
        }
        v[2 * finisher::kBands] = finisher::hold_millis(m.left);
        v[2 * finisher::kBands + 1] = finisher::hold_millis(m.right);
        return v;
    }

    std::atomic<std::uint32_t> seq_{0};
    std::atomic<bool> present_{false};
    std::array<std::atomic<std::int32_t>, kValues> values_{};
};

}  // namespace sonora::native
