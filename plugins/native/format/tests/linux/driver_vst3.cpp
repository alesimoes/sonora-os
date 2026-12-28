// SPDX-License-Identifier: GPL-3.0-or-later
//
// VST3 scenarios lazy, oversize, threads and late (bundle_driver.cpp).
#include "driver_block.h"
#include "proof_file.h"

namespace bundle_driver {

int vst3_lazy(const char* path) {
    Vst3 p;
    CHECK(p.open(path));
    // The host's rate and block size reach the instance here, on the main
    // thread; it never calls setActive().
    CHECK(p.setup(48000.0, 256));
    v3_param_id bypass = 0, cont = 0;
    CHECK(p.find_params(bypass, cont));
    Block b(256, p);
    Queue q{&kQueueVt, cont, 0, 0.3};
    Changes params{&kChangesVt, &q, 1};
    bool ok = true;
    g_allocations.store(0);
    g_counting.store(true);
    for (int k = 0; k < kBlocks; ++k) {
        // A parameter change in the first block, then plain blocks.
        ok = ok && b.run(p, 256, k == 0 ? &params : nullptr) == V3_OK;
    }
    g_counting.store(false);
    const long allocations = g_allocations.load();
    p.close();
    if (allocations != 0) std::fprintf(stderr, "%ld allocations inside process()\n", allocations);
    CHECK(ok);
    CHECK(allocations == 0);
    CHECK(b.finite());
    return 0;
}

int vst3_oversize(const char* path) {
    Vst3 p;
    CHECK(p.open(path));
    CHECK(p.setup(48000.0, 128));
    CHECK(v3_cpp_obj(p.comp)->set_active(p.comp, true) == V3_OK);
    Block b(512, p);
    CHECK(b.run(p, 128, nullptr) == V3_OK);
    // Four times the promised block: refused, and the host's buffers are
    // silent rather than stale.
    for (auto& o : b.out) {
        for (float& v : o) v = 7.0f;
    }
    const v3_result r = b.run(p, 512, nullptr);
    p.close();
    CHECK(r != V3_OK);
    for (const auto& o : b.out) {
        for (float v : o) CHECK(v == 0.0f);
    }
    return 0;
}

int vst3_threads(const char* path) {
    Vst3 p;
    CHECK(p.open(path));
    CHECK(p.setup(48000.0, 128));
    CHECK(v3_cpp_obj(p.comp)->set_active(p.comp, true) == V3_OK);
    CHECK(v3_cpp_obj(p.proc)->set_processing(p.proc, true) == V3_OK);
    v3_param_id bypass = 0, cont = 0;
    CHECK(p.find_params(bypass, cont));

    std::atomic<bool> stop{false};
    std::thread controller([&] {
        // What a host's main thread and Steinberg's validator do: set and
        // read back, while the audio thread runs.
        for (int k = 0; !stop.load(std::memory_order_relaxed); ++k) {
            v3_cpp_obj(p.ctrl)->set_parameter_normalised(p.ctrl, cont, (k & 1) ? 0.25 : 0.75);
            v3_cpp_obj(p.ctrl)->set_parameter_normalised(p.ctrl, bypass, (k & 2) ? 1.0 : 0.0);
            (void)v3_cpp_obj(p.ctrl)->get_parameter_normalised(p.ctrl, cont);
            (void)v3_cpp_obj(p.ctrl)->get_parameter_normalised(p.ctrl, bypass);
        }
    });
    Block b(128, p);
    // The same parameters automated from the audio thread: a point at
    // offset 0 (applied before run()) and one later (applied after it).
    Queue qs[2] = {{&kQueueVt, cont, 0, 0.0}, {&kQueueVt, bypass, 64, 0.0}};
    Changes params{&kChangesVt, qs, 2};
    bool ok = true;
    for (int k = 0; k < 2000; ++k) {
        qs[0].value = (k & 1) ? 0.1 : 0.9;
        qs[1].value = (k & 4) ? 1.0 : 0.0;
        ok = ok && b.run(p, 128, &params) == V3_OK;
    }
    stop.store(true);
    controller.join();
    CHECK(ok);
    CHECK(b.finite());

    // Whatever the race left, a value set now is the value held, and
    // process() keeps it.
    CHECK(v3_cpp_obj(p.ctrl)->set_parameter_normalised(p.ctrl, cont, 0.6) == V3_OK);
    CHECK(v3_cpp_obj(p.ctrl)->set_parameter_normalised(p.ctrl, bypass, 1.0) == V3_OK);
    CHECK(b.run(p, 128, nullptr) == V3_OK);
    const double got = v3_cpp_obj(p.ctrl)->get_parameter_normalised(p.ctrl, cont);
    const double got_bypass = v3_cpp_obj(p.ctrl)->get_parameter_normalised(p.ctrl, bypass);
    p.close();
    CHECK(std::fabs(got - 0.6) < 1e-6);
    CHECK(got_bypass == 1.0);
    return 0;
}

// Renders `blocks` blocks of 128 through a fresh instance at 48 kHz, with
// `q` (if any) in block `at`; returns every output channel, end to end.
std::vector<float> vst3_render(const char* path, int blocks, const Queue* q, int at) {
    Vst3 p;
    std::vector<float> all;
    if (!p.open(path) || (proof_file_wanted() && !vst3_load_proof_file(p)) || !p.setup(48000.0, 128) ||
        !p.state_param_queues() ||
        v3_cpp_obj(p.comp)->set_active(p.comp, true) != V3_OK ||
        v3_cpp_obj(p.proc)->set_processing(p.proc, true) != V3_OK) {
        p.close();
        return all;
    }
    Block b(128 * blocks, p);
    Block one(128, p);
    Queue copy{};
    if (q != nullptr) copy = *q;
    Changes params{&kChangesVt, &copy, 1};
    // g_state_params (--state-param), for a processor whose defaults do
    // nothing audible (the hum remover passes a signal with no hum through):
    // handed over in the first block, before the change under test.
    Changes state{&kChangesVt, p.queues.data(), static_cast<int32_t>(p.queues.size())};
    if (proof_file_wanted()) {
        // proof_file.h: silence until the file is handed over.
        for (auto& c : one.in) std::fill(c.begin(), c.end(), 0.0f);
        for (int k = 0; k < kProofWarmUp; ++k) one.run(p, 128, nullptr);
    }
    for (int k = 0; k < blocks; ++k) {
        for (std::size_t c = 0; c < one.in.size(); ++c)
            std::memcpy(one.in[c].data(), b.in[c].data() + 128 * k, 128 * sizeof(float));
        const bool change = q != nullptr && k == at, hand = k == 0 && !p.queues.empty();
        if (change && hand) {
            // A late change in block 0 too: both queues, the state first.
            std::vector<Queue> both = p.queues;
            both.push_back(copy);
            Changes joined{&kChangesVt, both.data(), static_cast<int32_t>(both.size())};
            one.run(p, 128, &joined);
        } else {
            one.run(p, 128, change ? &params : (hand ? &state : nullptr));
        }
        for (const auto& o : one.out) all.insert(all.end(), o.begin(), o.end());
    }
    p.close();
    return all;
}

// ADR-0011 Amendment 2: DPF applies a queue's point at offset 0 before
// run() and its last point after run(), so a change at offset 64 of block k
// is not heard in block k and is heard from the first sample of block k+1,
// exactly as if it had been sent at offset 0 of block k+1. Shown on the
// first parameter whose change this bundle makes audible at the default
// settings (the bypass, else a continuous one), so it holds for every
// bundle without knowing its parameters.
int vst3_late(const char* path) {
    // Long enough for the slowest default to show a change: the gate's
    // 20 ms hold keeps it open for 960 samples after its threshold moves.
    constexpr int kBlocksLate = 40, kAt = 4;
    Vst3 p;
    CHECK(p.open(path));
    const int32_t chans = p.channels;
    std::vector<Queue> candidates;
    for (int32_t i = 0, n = v3_cpp_obj(p.ctrl)->get_parameter_count(p.ctrl); i < n; ++i) {
        v3_param_info pi{};
        if (v3_cpp_obj(p.ctrl)->get_parameter_info(p.ctrl, i, &pi) != V3_OK) continue;
        if (pi.flags & V3_PARAM_READ_ONLY) continue;
        if (!(pi.flags & V3_PARAM_IS_BYPASS) && (!(pi.flags & V3_PARAM_CAN_AUTOMATE) || pi.step_count != 0))
            continue;
        // The far end of the range from the default (the top from the
        // middle: the gate's -40 dB threshold moved to 0 dB closes it).
        const double to = pi.default_normalised_value <= 0.5 ? 1.0 : 0.0;
        candidates.push_back({&kQueueVt, pi.param_id, 64, to});
    }
    p.close();

    const std::vector<float> plain = vst3_render(path, kBlocksLate, nullptr, 0);
    CHECK(!plain.empty());
    const std::size_t block = 128 * static_cast<std::size_t>(chans);
    for (const Queue& q : candidates) {
        const std::vector<float> late = vst3_render(path, kBlocksLate, &q, kAt);
        CHECK(late.size() == plain.size());
        bool audible = false;
        for (std::size_t i = block * (kAt + 1); i < late.size(); ++i) audible |= late[i] != plain[i];
        if (!audible) continue;
        Queue at_zero = q;
        at_zero.offset = 0;
        const std::vector<float> next = vst3_render(path, kBlocksLate, &at_zero, kAt + 1);
        CHECK(next.size() == plain.size());
        // Block kAt: as if nothing had been sent.
        for (std::size_t i = 0; i < block * (kAt + 1); ++i) CHECK(late[i] == plain[i]);
        // From block kAt + 1: the same as the change sent at its offset 0.
        for (std::size_t i = block * (kAt + 1); i < late.size(); ++i) CHECK(late[i] == next[i]);
        std::printf("ParamID %u at offset 64 of block %d: heard from offset 0 of block %d\n",
                    static_cast<unsigned>(q.id), kAt, kAt + 1);
        return 0;
    }
    if (g_passthrough) {
        std::printf("pass-through layout: no parameter changes its output, as declared\n");
        return 0;
    }
    std::fprintf(stderr, "no parameter of this bundle changes its output at the defaults\n");
    return 1;
}

// Any number of buses per direction, each with its own channel count: what
// Block cannot express (a key bus, a bus wider than declared).

}  // namespace bundle_driver
