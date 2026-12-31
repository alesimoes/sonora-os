// SPDX-License-Identifier: GPL-3.0-or-later
//
// The plugin TELEMETRY region, layout version 4 (ADR-0057, ADR-0272, ADR-0352, ADR-0396): what a plugin
// shows its editor that is not a parameter -- gain reduction, input and
// output level, and a magnitude-response curve -- carried from the plugin's
// process() to the engine's control thread, read-only on the engine's side.
//
// A THIRD region, beside the channel and clock regions of protocol.h, so
// that kLayoutVersion and every host already built are untouched. One per
// host process, kMaxInstances blocks, block n belonging to chain instance n.
// The engine creates it, hands the host a read-write descriptor and keeps
// its own PROT_READ mapping (the memfd path the clock region uses).
//
// Writer: the plugin's audio thread, through a SEQLOCK built from atomics:
// no lock, no allocation, no syscall, wait-free (a bounded number of
// stores).
//
// Version 2 (ADR-0272) adds, per block:
// - a second seqlock for the curves (`curve_seq`), so that the curves can
//   have a writer of their own: the host's control thread evaluates a
//   processor's ResponseModel off the audio thread and publishes the
//   result, while the audio thread keeps publishing meters. A curve has ONE
//   writer, either the processor's process() (the version 1 way, kept for
//   processors not yet moved) or the control thread, never both;
// - `spectrum_wanted`, set by the reader while an editor shows the
//   spectrum, read by the writer once per block;
// - the pre and post spectrum rings (telemetry_spectrum.h);
// - the graph's drag handles (`nodes`, at most kMaxTelemetryNodes), written
//   with the curves and under their seqlock.
// A version 1 reader compares the version word and refuses the region. Reader: the engine's CONTROL thread, never the audio thread. It
// retries a torn read a bounded number of times and otherwise keeps the last
// frame it had; it never waits for the plugin.
//
// Trust (protocol.h, "Trust"): the host process runs third-party code with
// this region mapped writable, so every word is untrusted when read. The
// reader checks the version and sizes, bounds every count before it indexes
// with it, and replaces a non-finite value; it never turns a word of the
// region into an offset or a pointer.
//
// Platform-neutral (ADR-0008): fixed-width integers, std::atomic and offsets.
#pragma once

#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <new>

#include "sonora/plugin/protocol.h"
#include "sonora/plugin/telemetry_spectrum.h"
#include "sonora/rt.h"

namespace sonora::plugin {

// Moves with any change to the structs below; the header carries it and a
// reader refuses a region of another version.
inline constexpr uint32_t kTelemetryVersion = 4;
inline constexpr uint32_t kTelemetryMagic = 0x4D454C53;  // "SLEM"
// Version 4 (ADR-0396 section 7): sixteen meters, was eight, so an EQ can show
// for each band both its gain and the level its threshold is compared with.
inline constexpr uint32_t kMaxTelemetryMeters = 16;
// Version 3 (ADR-0352): four curves, so a processor can show what it applies
// to the Mid and to the Side, what it found and what it aims at.
inline constexpr uint32_t kMaxTelemetryCurves = 4;
inline constexpr uint32_t kMaxCurvePoints = 128;
inline constexpr uint32_t kMaxTelemetryNodes = 16;
// What a node stands for (ADR-0272). Append-only; api::PluginNodeKind has
// the same numbers.
enum class TelemetryNodeKind : uint32_t { Band = 0, Threshold = 1, Knee = 2, Ceiling = 3 };
inline constexpr uint32_t kLastTelemetryNodeKind = static_cast<uint32_t>(TelemetryNodeKind::Ceiling);

// One drag handle of an editor's graph: where it sits, and the parameter
// table indices a gesture edits (-1: none). Plain data.
struct TelemetryNode {
    uint32_t kind = 0;      // TelemetryNodeKind
    int32_t band = -1;
    int32_t x_param = -1;   // horizontal drag
    int32_t y_param = -1;   // vertical drag
    int32_t q_param = -1;   // the wheel
    int32_t on_param = -1;  // a double-click toggles it
    uint32_t active = 1;    // 0: drawn hollow (band off)
    float x = 0.0f;
    float y = 0.0f;
};
// Fixed meter slots (ADR-0272 decision 3), so the engine knows which meter
// feeds the gain-reduction history without a descriptor lookup.
inline constexpr uint32_t kMeterSlotGainReduction = 0;
inline constexpr uint32_t kMeterSlotInput = 1;
inline constexpr uint32_t kMeterSlotOutput = 2;
inline constexpr uint32_t kMeterSlotBandGainReduction = 3;  // 3..7: per band
// How many times a reader retries a read that overlapped a write before it
// gives up and keeps the previous frame.
inline constexpr int kTelemetryReadAttempts = 8;

// One reading, copied out of a block. Plain data; lives on the reader's stack.
struct TelemetrySnapshot {
    // Meter frames plus curve publications the writers had finished; a new
    // value means something changed. 0: never written.
    uint32_t sequence = 0;
    uint32_t meter_mask = 0;  // bit n set: meters[n] holds a published, finite value
    float meters[kMaxTelemetryMeters] = {};
    uint32_t curve_points[kMaxTelemetryCurves] = {};  // 0: no curve
    float curves[kMaxTelemetryCurves][kMaxCurvePoints] = {};
    uint32_t node_count = 0;
    TelemetryNode nodes[kMaxTelemetryNodes] = {};
};

// One insert's block. Every field is an atomic so that a read that overlaps
// a write is not a data race; the seqlock makes the copy consistent.
struct TelemetryBlock {
    // Odd while the writer is inside a frame; seq / 2 counts finished frames.
    alignas(kCacheLine) std::atomic<uint32_t> seq;
    std::atomic<uint32_t> meter_mask;
    // Values the writer was handed that were not finite, replaced by 0.
    std::atomic<uint32_t> rejected;
    std::atomic<uint32_t> curve_points[kMaxTelemetryCurves];
    std::atomic<float> meters[kMaxTelemetryMeters];
    std::atomic<float> curves[kMaxTelemetryCurves][kMaxCurvePoints];
    // --- version 2 (ADR-0272) ---
    // The curves' own seqlock: odd while a curve is being written.
    alignas(kCacheLine) std::atomic<uint32_t> curve_seq;
    // Non-zero while the reader wants the spectrum rings filled. Written by
    // the reader's side (the engine through its writable mapping, or an
    // in-process owner), read by the writer once per block.
    std::atomic<uint32_t> spectrum_wanted;
    // The graph's nodes, under curve_seq: 7 words and 2 floats each, in
    // TelemetryNode's order.
    std::atomic<uint32_t> node_count;
    std::atomic<uint32_t> node_words[kMaxTelemetryNodes][7];
    std::atomic<float> node_xy[kMaxTelemetryNodes][2];
    SpectrumRing spectrum_pre;   // the processor's input, mono sum
    SpectrumRing spectrum_post;  // its output, mono sum

    // --- writer (the plugin's audio thread; one writer per block) ----------
    // begin/end bracket one frame; set_* go between them.
    void begin_write() noexcept SONORA_RT {
        const uint32_t s = seq.load(std::memory_order_relaxed);
        seq.store(s + 1, std::memory_order_relaxed);
        // The odd value must be visible before any field below changes.
        std::atomic_thread_fence(std::memory_order_release);
    }
    void end_write() noexcept SONORA_RT {
        const uint32_t s = seq.load(std::memory_order_relaxed);
        seq.store(s + 1, std::memory_order_release);
    }
    void set_meter(uint32_t slot, float value) noexcept SONORA_RT {
        if (slot >= kMaxTelemetryMeters) return;
        const bool ok = std::isfinite(value);
        if (!ok) rejected.fetch_add(1, std::memory_order_relaxed);
        meters[slot].store(ok ? value : 0.0f, std::memory_order_relaxed);
        meter_mask.store(meter_mask.load(std::memory_order_relaxed) | (1u << slot),
                         std::memory_order_relaxed);
    }
    // A curve longer than kMaxCurvePoints is cut, never written past its end.
    // Brackets itself with curve_seq, so it may be called inside a meter
    // frame (the version 1 way) or alone, from the curve's one writer.
    void set_curve(uint32_t index, const float* points, uint32_t count) noexcept SONORA_RT {
        if (index >= kMaxTelemetryCurves || points == nullptr) return;
        if (count > kMaxCurvePoints) count = kMaxCurvePoints;
        const uint32_t cs = curve_seq.load(std::memory_order_relaxed);
        curve_seq.store(cs + 1, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        for (uint32_t i = 0; i < count; ++i) {
            const float v = points[i];
            const bool ok = std::isfinite(v);
            if (!ok) rejected.fetch_add(1, std::memory_order_relaxed);
            curves[index][i].store(ok ? v : 0.0f, std::memory_order_relaxed);
        }
        curve_points[index].store(count, std::memory_order_relaxed);
        curve_seq.store(cs + 2, std::memory_order_release);
    }

    // The graph's nodes, replacing the last set; more than
    // kMaxTelemetryNodes are cut. Under curve_seq, by the curves' writer.
    void set_nodes(const TelemetryNode* in, uint32_t count) noexcept SONORA_RT {
        if (in == nullptr) count = 0;
        if (count > kMaxTelemetryNodes) count = kMaxTelemetryNodes;
        const uint32_t cs = curve_seq.load(std::memory_order_relaxed);
        curve_seq.store(cs + 1, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        for (uint32_t i = 0; i < count; ++i) {
            const TelemetryNode& n = in[i];
            const uint32_t w[7] = {n.kind, uint32_t(n.band), uint32_t(n.x_param), uint32_t(n.y_param),
                                   uint32_t(n.q_param), uint32_t(n.on_param), n.active};
            for (int k = 0; k < 7; ++k) node_words[i][k].store(w[k], std::memory_order_relaxed);
            const bool ok = std::isfinite(n.x) && std::isfinite(n.y);
            if (!ok) rejected.fetch_add(1, std::memory_order_relaxed);
            node_xy[i][0].store(ok ? n.x : 0.0f, std::memory_order_relaxed);
            node_xy[i][1].store(ok ? n.y : 0.0f, std::memory_order_relaxed);
        }
        node_count.store(count, std::memory_order_relaxed);
        curve_seq.store(cs + 2, std::memory_order_release);
    }

    // The writer's one load per block: fill the spectrum rings or not.
    bool spectrum_requested() const noexcept SONORA_RT {
        return spectrum_wanted.load(std::memory_order_relaxed) != 0;
    }
    // Feeds a ring when the reader wants it; nothing otherwise.
    void push_spectrum(bool post, const float* const* ch, uint32_t channels,
                       uint32_t frames) noexcept SONORA_RT {
        if (!spectrum_requested()) return;
        SpectrumRing& ring = post ? spectrum_post : spectrum_pre;
        const uint32_t bad = ring.push(ch, channels, frames);
        if (bad != 0) rejected.fetch_add(bad, std::memory_order_relaxed);
    }

    // --- reader (the engine's control thread) ------------------------------
    // True with `out` filled from one consistent frame. False: never written,
    // a count past the cap (only a scribbling plugin writes one), or every
    // attempt overlapped a write; the caller keeps its last frame. A meter
    // that is not finite loses its mask bit, a curve point that is not
    // finite reads 0.
    bool read(TelemetrySnapshot& out) const noexcept {
        TelemetrySnapshot t;
        uint32_t meter_frames = 0, curve_frames = 0;
        // Either half torn every time, or scribbled: keep the last frame.
        if (read_meters(t, meter_frames) <= 0) return false;
        if (read_curves(t, curve_frames) <= 0) return false;
        t.sequence = meter_frames + curve_frames;
        if (t.sequence == 0) return false;
        out = t;
        return true;
    }

private:
    // 1: read (or never written: frames 0), 0: every attempt overlapped a
    // write, -1: a scribbled count. The meters and the curves are read
    // under their own seqlocks; each is consistent, the pair need not be.
    int read_meters(TelemetrySnapshot& t, uint32_t& frames) const noexcept {
        for (int attempt = 0; attempt < kTelemetryReadAttempts; ++attempt) {
            const uint32_t s1 = seq.load(std::memory_order_acquire);
            if (s1 == 0) {
                frames = 0;
                return 1;
            }
            if ((s1 & 1u) != 0) continue;
            uint32_t mask = meter_mask.load(std::memory_order_relaxed);
            float m[kMaxTelemetryMeters];
            for (uint32_t i = 0; i < kMaxTelemetryMeters; ++i) {
                m[i] = meters[i].load(std::memory_order_relaxed);
            }
            std::atomic_thread_fence(std::memory_order_acquire);
            if (seq.load(std::memory_order_relaxed) != s1) continue;
            mask &= (1u << kMaxTelemetryMeters) - 1;
            for (uint32_t i = 0; i < kMaxTelemetryMeters; ++i) {
                if (!std::isfinite(m[i])) mask &= ~(1u << i);
                t.meters[i] = m[i];
            }
            t.meter_mask = mask;
            frames = s1 / 2;
            return 1;
        }
        return 0;
    }
    int read_curves(TelemetrySnapshot& t, uint32_t& frames) const noexcept {
        for (int attempt = 0; attempt < kTelemetryReadAttempts; ++attempt) {
            const uint32_t s1 = curve_seq.load(std::memory_order_acquire);
            if (s1 == 0) {
                frames = 0;
                return 1;
            }
            if ((s1 & 1u) != 0) continue;
            bool bad = false;
            for (uint32_t c = 0; c < kMaxTelemetryCurves; ++c) {
                const uint32_t n = curve_points[c].load(std::memory_order_relaxed);
                if (n > kMaxCurvePoints) {
                    bad = true;
                    break;
                }
                t.curve_points[c] = n;
                for (uint32_t i = 0; i < n; ++i) {
                    t.curves[c][i] = curves[c][i].load(std::memory_order_relaxed);
                }
            }
            const uint32_t nodes_n = node_count.load(std::memory_order_relaxed);
            if (nodes_n > kMaxTelemetryNodes) bad = true;
            t.node_count = bad ? 0 : nodes_n;
            for (uint32_t i = 0; i < t.node_count; ++i) {
                uint32_t w[7];
                for (int k = 0; k < 7; ++k) w[k] = node_words[i][k].load(std::memory_order_relaxed);
                TelemetryNode& o = t.nodes[i];
                o.kind = w[0];
                o.band = int32_t(w[1]);
                o.x_param = int32_t(w[2]);
                o.y_param = int32_t(w[3]);
                o.q_param = int32_t(w[4]);
                o.on_param = int32_t(w[5]);
                o.active = w[6] != 0 ? 1u : 0u;
                o.x = node_xy[i][0].load(std::memory_order_relaxed);
                o.y = node_xy[i][1].load(std::memory_order_relaxed);
            }
            std::atomic_thread_fence(std::memory_order_acquire);
            if (curve_seq.load(std::memory_order_relaxed) != s1) continue;
            if (bad) return -1;
            for (uint32_t c = 0; c < kMaxTelemetryCurves; ++c) {
                for (uint32_t i = 0; i < t.curve_points[c]; ++i) {
                    if (!std::isfinite(t.curves[c][i])) t.curves[c][i] = 0.0f;
                }
            }
            for (uint32_t i = 0; i < t.node_count; ++i) {
                if (!std::isfinite(t.nodes[i].x)) t.nodes[i].x = 0.0f;
                if (!std::isfinite(t.nodes[i].y)) t.nodes[i].y = 0.0f;
            }
            frames = s1 / 2;
            return 1;
        }
        return 0;
    }
};

struct TelemetryHeader {
    uint32_t magic;
    uint32_t version;       // kTelemetryVersion
    uint32_t header_bytes;  // sizeof(TelemetryHeader)
    uint32_t block_bytes;   // sizeof(TelemetryBlock)
    uint32_t instance_count;
    uint32_t reserved[3];
};

static_assert(std::atomic<float>::is_always_lock_free, "telemetry floats must be lock-free");
static_assert(std::atomic<uint32_t>::is_always_lock_free, "telemetry words must be lock-free");
static_assert(sizeof(std::atomic<float>) == sizeof(float), "telemetry floats are plain floats");
static_assert(sizeof(TelemetryHeader) == 32, "TelemetryHeader is 32 bytes");
static_assert(alignof(TelemetryBlock) == kCacheLine, "a block starts on its own cache line");
static_assert(kMaxTelemetryMeters <= 32, "the meter mask is one word");

constexpr std::size_t telemetry_blocks_offset() {
    return align_up(sizeof(TelemetryHeader), kCacheLine);
}
constexpr std::size_t telemetry_block_offset(uint32_t instance) {
    return telemetry_blocks_offset() + std::size_t(instance) * sizeof(TelemetryBlock);
}
// A block for each of kMaxInstances, so the region's size is a constant and
// a host never needs to be told it.
constexpr std::size_t telemetry_region_size() { return telemetry_block_offset(kMaxInstances); }

// Control thread, once, on memory of telemetry_region_size() bytes aligned
// to kCacheLine. An atomic in raw memory is not alive until it is
// constructed, so every block is.
inline void telemetry_init(void* base, uint32_t instances) {
    auto* h = static_cast<TelemetryHeader*>(base);
    h->magic = kTelemetryMagic;
    h->version = kTelemetryVersion;
    h->header_bytes = sizeof(TelemetryHeader);
    h->block_bytes = sizeof(TelemetryBlock);
    h->instance_count = instances > kMaxInstances ? kMaxInstances : instances;
    h->reserved[0] = h->reserved[1] = h->reserved[2] = 0;
    for (uint32_t b = 0; b < kMaxInstances; ++b) {
        auto* t = new (static_cast<char*>(base) + telemetry_block_offset(b)) TelemetryBlock;
        t->seq.store(0, std::memory_order_relaxed);
        t->meter_mask.store(0, std::memory_order_relaxed);
        t->rejected.store(0, std::memory_order_relaxed);
        t->curve_seq.store(0, std::memory_order_relaxed);
        t->spectrum_wanted.store(0, std::memory_order_relaxed);
        t->spectrum_pre.init();
        t->spectrum_post.init();
        t->node_count.store(0, std::memory_order_relaxed);
        for (auto& n : t->node_words) {
            for (auto& w : n) w.store(0, std::memory_order_relaxed);
        }
        for (auto& n : t->node_xy) {
            for (auto& v : n) v.store(0.0f, std::memory_order_relaxed);
        }
        for (auto& c : t->curve_points) c.store(0, std::memory_order_relaxed);
        for (auto& m : t->meters) m.store(0.0f, std::memory_order_relaxed);
        for (auto& c : t->curves) {
            for (auto& p : c) p.store(0.0f, std::memory_order_relaxed);
        }
    }
}

// Does a mapped region look like ours? Reads the header into private values;
// the caller computes block addresses from telemetry_block(), never from the
// header's words.
inline bool telemetry_header_valid(const void* base, uint32_t& instances) {
    const auto* h = static_cast<const TelemetryHeader*>(base);
    if (h->magic != kTelemetryMagic || h->version != kTelemetryVersion ||
        h->header_bytes != sizeof(TelemetryHeader) || h->block_bytes != sizeof(TelemetryBlock) ||
        h->instance_count > kMaxInstances) {
        return false;
    }
    instances = h->instance_count;
    return true;
}

inline const TelemetryBlock* telemetry_block(const void* base, uint32_t instance) {
    return instance >= kMaxInstances
               ? nullptr
               : reinterpret_cast<const TelemetryBlock*>(static_cast<const char*>(base) +
                                                         telemetry_block_offset(instance));
}
inline TelemetryBlock* telemetry_block(void* base, uint32_t instance) {
    return instance >= kMaxInstances
               ? nullptr
               : reinterpret_cast<TelemetryBlock*>(static_cast<char*>(base) +
                                                   telemetry_block_offset(instance));
}

}  // namespace sonora::plugin
