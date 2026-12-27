// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0237, amendment of 2026-12-27, on PluginHosting and real hosts, the
// server's loop in miniature: a reconfiguring value held back while a take
// is open and applied after it, the other plug-in of the chain keeping the
// state only its running instance had, one undone before it was applied, and
// the old host gone at the end.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "chain_edit_rig.h"
#include "sonora/api/state_block.h"
#include "sonora/model/history.h"
#include "sonora/model/operations.h"
#include "sonora/playback_controller.h"
#include "sonora/plugin/host_control.h"
#include "sonora/plugin_hosting.h"
#include "sonora/plugin_scanner.h"
#include "sonora/session.h"

using namespace sonora;

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}

constexpr uint32_t kBlock = 128;
constexpr model::Id kTrack = 100, kLatchedInsert = 500, kStateInsert = 501;
const std::string kDir = "test_plugin_reconfigure_session";
const std::string kScratch = "test_plugin_reconfigure_scratch";

uint64_t now_ns() {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now().time_since_epoch())
                        .count());
}
uint64_t now_ms() { return now_ns() / 1'000'000; }

struct Rig {
    std::unique_ptr<Session> session;
    std::unique_ptr<PlaybackController> ctl;
    std::unique_ptr<PluginScanner> scanner;
    std::unique_ptr<PluginHosting> hosting;
    model::History history;
    std::vector<float> out[2];
    float* outs[2];

    explicit Rig(const chain_edit::Args& a) : history(model::new_session(model::SessionSettings{})) {
        std::filesystem::remove_all(kDir);
        SessionConfig cfg;
        cfg.dir = kDir;
        cfg.track_count = 1;
        cfg.ring_seconds = 0.1;
        cfg.playback.chunk_frames = 256;
        cfg.playback.window_seconds = 0.02;
        cfg.playback.pool_chunks = 128;
        cfg.playback.max_block_frames = 256;
        cfg.playback.max_segments = 64;
        cfg.playback.max_param_stores = 16;
        session = std::make_unique<Session>(cfg);
        session->create_dirs();
        for (int o = 0; o < 2; ++o) {
            out[o].assign(kBlock, 0.f);
            outs[o] = out[o].data();
        }
        ctl = std::make_unique<PlaybackController>(*session);
        PluginHostingConfig hc;
        hc.host_path = a.host;
        hc.bundles = a.bundles;
        hc.block_frames = kBlock;
        hc.max_block_frames = 256;
        hc.max_stores = 16;
        hc.plugin_scratch_root = std::filesystem::absolute(kScratch).string();
        PluginScannerConfig sc;
        sc.host_path = a.host;
        sc.bundles = a.bundles;
        sc.scan_at_start = false;
        scanner = std::make_unique<PluginScanner>(sc);
        hosting = std::make_unique<PluginHosting>(*session, hc, *scanner);
        ctl->set_chain_resolver(
            [this](const model::TrackEdit& t, uint32_t e, ChainBinding& b) { hosting->resolve(t, e, b); });
    }
    ~Rig() {
        hosting.reset();
        scanner.reset();
        ctl.reset();
        session.reset();
        std::filesystem::remove_all(kDir);
        std::filesystem::remove_all(kScratch);
    }

    void apply(const model::Operation& op) {
        std::string e;
        if (!history.apply(op, e)) {
            std::printf("  apply refused: %s\n", e.c_str());
            ++failures;
        }
    }
    void show(bool opened) {
        hosting->show(history.current(), opened);
        replan();
    }
    void replan() {
        std::string e;
        if (ctl->show(history.current(), e)) hosting->built(ctl->last_built_epoch());
        else std::printf("  plan refused: %s\n", e.c_str());
    }
    void set_latched(float v) {
        apply(model::SetInsertParams{kLatchedInsert, {{"latched", v}}});
        show(false);
    }
    void turn() {
        backend::AudioBlock b{};
        b.outputs = outs;
        b.output_count = 2;
        b.nframes = kBlock;
        b.callback_ns = now_ns();
        session->process(b);
        if (!session->reader().running()) session->reader().run_pass();
        scanner->exchange(false);
        PluginHosting::PollResult r = hosting->poll(now_ms(), history.current(), ctl->oldest_live_epoch());
        for (const model::Operation& op : r.ops) apply(op);
        if (r.replan || !r.ops.empty()) show(false);
        ctl->pump();
        std::this_thread::sleep_for(std::chrono::microseconds(2667));
    }
    bool until(const std::function<bool()>& pred, uint64_t max_ms) {
        const uint64_t end = now_ms() + max_ms;
        while (now_ms() < end) {
            if (pred()) return true;
            turn();
        }
        return pred();
    }
    const PlanNode* chain_node() const {
        const PlaybackPlan* p = session->plans().current();
        if (!p) return nullptr;
        for (uint32_t i = 0; i < p->node_count; ++i)
            if (p->nodes[i].kind == NodeKind::InsertChain) return &p->nodes[i];
        return nullptr;
    }
    bool bound_at(uint32_t latency) const {
        const PlanNode* n = chain_node();
        return n && n->channel_slot != kNoChannelSlot && n->channel_slot != kSilentChannelSlot &&
               n->latency_frames == latency;
    }
    // The state plug-in's run() count, read from its running host; -1 when
    // it could not be.
    int64_t blocks_counted() {
        hosting->request_states(kStateInsert, history.current());
        std::vector<PluginHosting::Flush> done;
        until(
            [&] {
                for (PluginHosting::Flush& f : hosting->take_flushes()) done.push_back(std::move(f));
                return !done.empty();
            },
            8000);
        if (done.size() != 1 || done[0].states.size() != 1) return -1;
        plugin::control::StateBlob b;
        std::string e;
        if (!plugin::control::decode_state_blob(done[0].states[0].bytes, b, e) || b.sections.empty()) return -1;
        const std::string& s = b.sections[0];
        const std::size_t at = s.find("blocks");
        const std::size_t d = at == std::string::npos ? at : s.find_first_of("0123456789", at + 6);
        return d == std::string::npos ? -1 : std::strtoll(s.c_str() + d, nullptr, 10);
    }
};

model::AddInsert insert_op(model::Id insert, uint8_t slot, const char* uri) {
    model::AddInsert op;
    op.track = kTrack;
    op.insert = insert;
    op.slot = slot;
    op.plugin = model::PluginRef{model::PluginFormat::Lv2, uri, uri, "test"};
    return op;
}

void run(const chain_edit::Args& a) {
    Rig rig(a);
    model::AddTrack track;
    track.track = kTrack;
    track.playlist = 101;
    track.name = "A";
    track.playlist_name = "A.01";
    track.mix.input.push_back(0);
    rig.apply(track);
    rig.apply(insert_op(kLatchedInsert, 0, "urn:sonora:test#latched"));
    rig.apply(insert_op(kStateInsert, 1, "urn:sonora:test#state"));
    rig.show(true);
    check(rig.until([&] { return rig.bound_at(kBlock); }, 15000), "running, the setting at its default");
    check(!rig.hosting->reconfiguring() && rig.hosting->chain_ready(kTrack), "ready, nothing to apply");
    for (int i = 0; i < 400; ++i) rig.turn();
    const int64_t before = rig.blocks_counted();
    check(before >= 200, "the state plug-in has counted its blocks");
    const uint32_t slot = rig.chain_node()->channel_slot;

    // A take is open: the chain is not touched, and says it is behind.
    rig.hosting->hold_reconfigure(true);
    rig.set_latched(1.f);
    const uint64_t held_since = now_ms();
    bool untouched = true;
    while (now_ms() - held_since < 600) {
        rig.turn();
        untouched = untouched && rig.hosting->hosts() == 1 && rig.bound_at(kBlock);
    }
    check(untouched, "during a take no host is started and the old one plays");
    check(rig.hosting->reconfiguring() && !rig.hosting->chain_ready(kTrack), "it says a setting waits");

    rig.hosting->hold_reconfigure(false);
    check(rig.until([&] { return rig.bound_at(kBlock + 100); }, 15000), "after the take it applies: latency 228");
    check(rig.chain_node()->channel_slot != slot, "on a new host");
    check(rig.until([&] { return rig.hosting->hosts() == 1 && !rig.hosting->bridging(); }, 5000),
          "the old one left");
    check(!rig.hosting->reconfiguring() && rig.hosting->chain_ready(kTrack), "ready again");
    // The document names no state: only the running instance had the count.
    const int64_t after = rig.blocks_counted();
    std::printf("  %lld blocks before, %lld after\n", (long long)before, (long long)after);
    check(after > before, "the other plug-in kept its state");
    check(rig.hosting->faults().empty() && rig.hosting->held_notices().empty(), "no fault, no notice");

    // Undone before the new host is in: the old binding never stops.
    const uint32_t now_slot = rig.chain_node()->channel_slot;
    rig.set_latched(0.f);
    rig.until([&] { return rig.hosting->hosts() > 1; }, 5000);
    rig.set_latched(1.f);
    check(rig.until([&] { return !rig.hosting->reconfiguring() && rig.hosting->hosts() == 1; }, 5000),
          "a value put back lets the start go");
    check(rig.bound_at(kBlock + 100) && rig.chain_node()->channel_slot == now_slot, "and the chain played on");
}

}  // namespace

int main(int argc, char** argv) {
    const chain_edit::Args a = chain_edit::parse(argc, argv);
    if (a.host.empty()) {
        std::fprintf(stderr, "usage: --host HOST --bundle BUNDLE\n");
        return 2;
    }
    std::printf("plugin reconfigure hosting:\n");
    run(a);
    return failures == 0 ? 0 : 1;
}
