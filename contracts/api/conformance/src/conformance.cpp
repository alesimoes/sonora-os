// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/api/conformance.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <utility>
#include <sstream>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "sonora/api/state_block.h"
#include "sonora/api/wire.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/preset_step.h"
#include "sonora/model/replication.h"
#include "sonora/model/session_file.h"

namespace sonora::api::conformance {

namespace {

// The tracks a fresh engine's document has: one per input. track_count is
// the engine's capacity (ADR-0271); an engine before that sent no
// input_count apart from its tracks.
uint32_t document_tracks(const Hello& h) {
    return h.input_count != 0 && h.input_count < h.track_count ? h.input_count : h.track_count;
}

constexpr uint64_t kStepNs = 2'000'000;
// Long enough for a real engine's control thread and publisher under a
// sanitizer; a fake answers on the first poll.
constexpr int kMaxSteps = 2500;

#define EXPECT(cond, why)                                         \
    do {                                                          \
        if (!(cond)) {                                            \
            std::fprintf(stderr, "    %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return fail(why);                                     \
        }                                                         \
    } while (0)

class Check {
public:
    Check(Rig& rig, const char* name) : rig_(rig), name_(name) {}

    int fail(const std::string& why) {
        std::fprintf(stderr, "FAIL %s [%s]: %s\n", name_, rig_.name(), why.c_str());
        return 1;
    }
    int ok() {
        std::printf("ok   %s [%s]\n", name_, rig_.name());
        return 0;
    }
    int skip(const char* why) {
        std::printf("SKIP %s [%s]: %s\n", name_, rig_.name(), why);
        return 0;
    }

protected:
    Rig& rig_;
    const char* name_;
};

bool mentions(const std::string& text, const char* needle) {
    if (text.find(needle) != std::string::npos) return true;
    std::fprintf(stderr, "    expected \"%s\" in: %s\n", needle, text.c_str());
    return false;
}

// An engine, connected, and everything it has said so far.
struct Session {
    std::unique_ptr<EngineControl> engine;
    Inbox inbox;
    model::Replica replica;
    std::string error;

    bool open(Rig& rig) {
        engine = rig.make(kProtocolVersion, kStateLayoutVersion);
        return engine && engine->connect(error);
    }

    // Polls until `pred` holds, letting time pass between polls.
    bool until(Rig& rig, const std::function<bool()>& pred) {
        for (int i = 0; i < kMaxSteps; ++i) {
            engine->poll(inbox);
            feed_replica();
            if (pred()) return true;
            rig.wait_ns(kStepNs);
        }
        engine->poll(inbox);
        feed_replica();
        return pred();
    }

    const CommandReply* reply(uint64_t seq) const {
        for (const auto& r : inbox.replies) {
            if (r.seq == seq) return &r;
        }
        return nullptr;
    }

    bool await(Rig& rig, uint64_t seq, CommandReply& out) {
        if (!until(rig, [&]() { return reply(seq) != nullptr; })) return false;
        out = *reply(seq);
        return true;
    }

    // For a reply to work the engine does on a thread of its own (Save As
    // copies the audio): the wait ends when the reply is in, or when the
    // engine stops publishing for a whole `until` window. A fixed count of
    // polls failed under load, where the copy was merely slow.
    bool await_work(Rig& rig, uint64_t seq, CommandReply& out) {
        uint64_t seen = engine->state().transport().heartbeat;
        int idle = 0;
        while (idle < kMaxSteps) {
            engine->poll(inbox);
            feed_replica();
            if (const CommandReply* r = reply(seq)) {
                out = *r;
                return true;
            }
            const uint64_t hb = engine->state().transport().heartbeat;
            idle = hb != seen ? 0 : idle + 1;
            seen = hb;
            rig.wait_ns(kStepNs);
        }
        return false;
    }

    // Waits until a publish has begun and ended since this call, so what
    // the state block says reflects every reply already received. A read
    // straight after a reply can still show the publish before it, and a
    // check that something did not change would pass on stale state.
    bool next_publish(Rig& rig) {
        const uint64_t hb = engine->state().transport().heartbeat;
        return until(rig, [&]() { return engine->state().transport().heartbeat >= hb + 2; });
    }

    const EngineEvent* last_event(EventKind kind) const {
        for (auto it = inbox.events.rbegin(); it != inbox.events.rend(); ++it) {
            if (it->kind == kind) return &*it;
        }
        return nullptr;
    }
    std::size_t count_events(EventKind kind) const {
        std::size_t n = 0;
        for (const auto& e : inbox.events) n += e.kind == kind ? 1 : 0;
        return n;
    }

    uint64_t command(const std::string& id, int32_t target = -1, const std::string& argument = {}) {
        CommandRequest r;
        r.command = id;
        r.target = target;
        r.argument = argument;
        return engine->send(r);
    }

    // Every model update goes to the replica as it arrives, the way an
    // interface's tick would hand it on.
    static_assert(static_cast<int>(model::ReplicationUpdate::Kind::SnapshotPart) ==
                          static_cast<int>(ModelUpdateKind::SnapshotPart),
                  "the model's update kinds and the wire's are listed in the same order");
    void feed_replica() {
        for (; fed_ < inbox.model.size(); ++fed_) {
            const ModelUpdate& m = inbox.model[fed_];
            model::ReplicationUpdate u;
            // The two enums list the same kinds in the same order.
            u.kind = static_cast<model::ReplicationUpdate::Kind>(m.kind);
            u.part_count = m.part_count;
            u.part_bytes = m.part_bytes;
            u.revision = m.revision;
            u.undo_floor = m.undo_floor;
            u.next_id = m.next_id;
            u.bytes = m.bytes;
            u.label = m.label;
            std::string why;
            if (!replica.receive(u, why)) replica_error = why;
        }
    }

    std::size_t fed_ = 0;
    std::string replica_error;
};

int check_hello(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            const Hello& h = s.engine->hello();
            EXPECT(h.protocol_version == kProtocolVersion, "hello names another protocol");
            EXPECT(h.state_layout_version == kStateLayoutVersion, "hello names another layout");
            EXPECT(h.sample_rate > 0, "no sample rate");
            EXPECT(h.track_count > 0, "no tracks");
            EXPECT(h.track_names.size() == h.track_count, "a name per track");
            EXPECT(s.engine->state().attached(), "the state block is not attached");
            EXPECT(s.engine->state().track_count() == h.track_count,
                   "the state block and Hello disagree on the track count");
            for (const std::string& id : h.implemented_commands) {
                EXPECT(is_engine_command(id), id + " is announced but is not an Engine command");
            }
            for (const char* id : {"transport.record", "transport.stop",
                                   "transport.toggle_record", "track.toggle_arm"}) {
                EXPECT(std::find(h.implemented_commands.begin(), h.implemented_commands.end(),
                                 id) != h.implemented_commands.end(),
                       std::string(id) + " is not announced");
            }
            return ok();
        }
    };
    return C(rig, "hello").go();
}

int check_version_mismatch(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            std::string error;
            auto newer = rig_.make(kProtocolVersion + 1, kStateLayoutVersion);
            EXPECT(!newer->connect(error), "a newer protocol was accepted");
            EXPECT(mentions(error, std::to_string(kProtocolVersion + 1).c_str()) &&
                       mentions(error, "protocol"),
                   "the refusal does not name the versions");
            // An engine from before the last bump: a version-3 engine sends
            // no Compound, but a version-4 interface would send it one.
            error.clear();
            auto older = rig_.make(kProtocolVersion - 1, kStateLayoutVersion);
            EXPECT(!older->connect(error), "an older protocol was accepted");
            EXPECT(mentions(error, std::to_string(kProtocolVersion - 1).c_str()) &&
                       mentions(error, std::to_string(kProtocolVersion).c_str()),
                   "the refusal of an older engine does not name both versions");
            error.clear();
            auto layout = rig_.make(kProtocolVersion, kStateLayoutVersion + 1);
            EXPECT(!layout->connect(error), "another state layout was accepted");
            EXPECT(mentions(error, "layout"), "the refusal does not name the layout");
            return ok();
        }
    };
    return C(rig, "version mismatch refused").go();
}

int check_dispatch_results(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            // Seqs rise across every kind of request.
            const uint64_t a = s.command("no.such.command");
            const uint64_t b = s.command("tool.smart");
            std::string unhandled;
            for (const auto& spec : command_catalog()) {
                const auto& impl = s.engine->hello().implemented_commands;
                if (spec.domain == CommandDomain::Engine &&
                    std::find(impl.begin(), impl.end(), spec.id) == impl.end()) {
                    unhandled = spec.id;
                    break;
                }
            }
            const uint64_t c = unhandled.empty() ? 0 : s.command(unhandled);
            ParameterChange p;
            p.track = 0;
            p.value = 1.0f;
            const uint64_t d = s.engine->send(p);
            EXPECT(a >= 1 && b > a && d > b && (c == 0 || (c > b && d > c)),
                   "seqs do not rise");
            CommandReply r;
            EXPECT(s.await(rig_, a, r), "no reply to an unknown command");
            EXPECT(r.result == DispatchResult::UnknownCommand, "unknown command not refused");
            EXPECT(s.await(rig_, b, r), "no reply to an interface command");
            EXPECT(r.result == DispatchResult::NotImplemented,
                   "the engine ran an Interface command");
            if (c != 0) {
                EXPECT(s.await(rig_, c, r), "no reply to an unhandled command");
                EXPECT(r.result == DispatchResult::NotImplemented,
                       unhandled + " has no handler and was not NotImplemented");
            }
            EXPECT(s.await(rig_, d, r), "no reply to a parameter change");
            // In the order they were sent.
            std::vector<uint64_t> order;
            for (const auto& x : s.inbox.replies) order.push_back(x.seq);
            EXPECT(std::is_sorted(order.begin(), order.end()), "replies out of order");
            return ok();
        }
    };
    return C(rig, "dispatch results and seqs").go();
}

int check_arming(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            // An engine track past the document's is not armable (ADR-0271).
            const uint32_t n = document_tracks(s.engine->hello());
            StateView& v = s.engine->state();
            CommandReply r;
            EXPECT(s.await(rig_, s.command("track.toggle_arm"), r), "no reply");
            EXPECT(r.result == DispatchResult::Failed && mentions(r.message, "no track given"),
                   "an arm without a target guessed a track");
            EXPECT(s.await(rig_, s.command("track.toggle_arm", static_cast<int32_t>(n)), r),
                   "no reply");
            EXPECT(r.result == DispatchResult::Failed &&
                       mentions(r.message, ("there is no track " + std::to_string(n + 1)).c_str()),
                   "an arm past the last track was not refused by name");
            EXPECT(s.await(rig_, s.command("track.toggle_arm", 0), r), "no reply");
            EXPECT(r.result == DispatchResult::Ok, "arming track 1 failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return v.track(0).armed(); }),
                   "the state block never showed track 1 armed");
            EXPECT(!v.track(1).armed() || n < 2, "arming track 1 armed track 2");
            EXPECT(s.await(rig_, s.command("track.arm_all"), r) && r.result == DispatchResult::Ok,
                   "arm_all failed");
            EXPECT(s.until(rig_, [&]() {
                       for (uint32_t i = 0; i < n; ++i) if (!v.track(i).armed()) return false;
                       return true;
                   }),
                   "arm_all did not arm every track");
            EXPECT(s.await(rig_, s.command("track.disarm_all"), r) &&
                       r.result == DispatchResult::Ok,
                   "disarm_all failed");
            EXPECT(s.until(rig_, [&]() {
                       for (uint32_t i = 0; i < n; ++i) if (v.track(i).armed()) return false;
                       return true;
                   }),
                   "disarm_all left a track armed");
            return ok();
        }
    };
    return C(rig, "arming").go();
}

int check_take(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            StateView& v = s.engine->state();
            CommandReply r;
            EXPECT(s.await(rig_, s.command("transport.record"), r), "no reply");
            EXPECT(r.result == DispatchResult::Failed && mentions(r.message, "no track is armed"),
                   "a take with nothing armed was not refused by name");

            EXPECT(s.await(rig_, s.command("track.toggle_arm", 0), r) &&
                       r.result == DispatchResult::Ok,
                   "arming failed");
            EXPECT(s.until(rig_, [&]() { return !v.transport().stale; }), "state is stale");
            const int32_t take = v.transport().take;
            EXPECT(take >= 1, "no take number");
            EXPECT(s.await(rig_, s.command("transport.record"), r), "no reply");
            EXPECT(r.result == DispatchResult::Ok, "record failed: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       return v.transport().state == TransportState::Recording &&
                              v.transport().playhead > 0;
                   }),
                   "the state block never showed a take running");
            EXPECT(v.transport().take == take, "the open take is not the one announced");

            // A second record press leaves the take alone.
            EXPECT(s.await(rig_, s.command("transport.record"), r) &&
                       r.result == DispatchResult::Ok,
                   "a second record press failed");
            EXPECT(s.next_publish(rig_), "nothing published after the second press");
            EXPECT(v.transport().state == TransportState::Recording &&
                       v.transport().take == take,
                   "the second press stopped the take or opened another");

            for (const char* id : {"track.toggle_arm", "track.arm_all", "track.disarm_all"}) {
                EXPECT(s.await(rig_, s.command(id, 0), r), "no reply");
                EXPECT(r.result == DispatchResult::Failed && mentions(r.message, "during a take"),
                       std::string(id) + " was not refused during a take");
            }
            EXPECT(s.next_publish(rig_), "nothing published after the refusals");
            EXPECT(v.track(0).armed(), "a refused disarm disarmed track 1");

            EXPECT(s.await(rig_, s.command("transport.stop"), r), "no reply");
            EXPECT(r.result == DispatchResult::Ok, "stop failed: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       const TransportSnapshot t = v.transport();
                       return t.state == TransportState::Stopped && t.take == take + 1;
                   }),
                   "after stop, the next take number was not announced");
            EXPECT(s.await(rig_, s.command("transport.stop"), r) &&
                       r.result == DispatchResult::Ok,
                   "stop while stopped failed");
            return ok();
        }
    };
    return C(rig, "a take").go();
}

// A roll (ADR-0009, update "playback on the M4/M7 control server", item 4):
// play is answered at once and rolls once the window is resident, the
// playhead advances, stop holds it where it is, return to zero moves it to
// 0, and none of it uses a take number.
int check_play(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            StateView& v = s.engine->state();
            const auto& impl = s.engine->hello().implemented_commands;
            for (const char* id :
                 {"transport.play", "transport.toggle_play", "transport.return_to_zero"}) {
                EXPECT(std::find(impl.begin(), impl.end(), id) != impl.end(),
                       std::string(id) + " is not announced");
            }
            EXPECT(s.until(rig_, [&]() { return !v.transport().stale; }), "state is stale");
            const int32_t take = v.transport().take;
            const uint64_t from = v.transport().playhead;
            CommandReply r;
            EXPECT(s.await(rig_, s.command("transport.play"), r), "no reply to play");
            EXPECT(r.result == DispatchResult::Ok, "play failed: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       const TransportSnapshot t = v.transport();
                       return t.state == TransportState::Rolling && t.playhead > from;
                   }),
                   "the state block never showed a roll");
            const uint64_t rolled = v.transport().playhead;
            EXPECT(s.until(rig_, [&]() { return v.transport().playhead > rolled; }),
                   "the playhead did not advance while rolling");

            EXPECT(s.await(rig_, s.command("transport.stop"), r) &&
                       r.result == DispatchResult::Ok,
                   "stop failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return v.transport().state == TransportState::Stopped; }),
                   "the roll did not stop");
            EXPECT(s.next_publish(rig_), "nothing published after the stop");
            const uint64_t held = v.transport().playhead;
            EXPECT(s.next_publish(rig_), "nothing published while stopped");
            EXPECT(v.transport().playhead == held, "the playhead moved while stopped");
            EXPECT(v.transport().take == take, "a roll used a take number");

            EXPECT(s.await(rig_, s.command("transport.return_to_zero"), r) &&
                       r.result == DispatchResult::Ok,
                   "return to zero failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return v.transport().playhead == 0; }),
                   "return to zero did not move the playhead to 0");

            EXPECT(s.await(rig_, s.command("transport.toggle_play"), r) &&
                       r.result == DispatchResult::Ok,
                   "toggle_play failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return v.transport().state == TransportState::Rolling; }),
                   "toggle_play did not roll");
            EXPECT(s.await(rig_, s.command("transport.toggle_play"), r) &&
                       r.result == DispatchResult::Ok,
                   "the second toggle_play failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return v.transport().state == TransportState::Stopped; }),
                   "the second toggle_play did not stop the roll");

            // Space is toggle_play in both shipped keymaps and the only key
            // there that stops a take.
            EXPECT(s.await(rig_, s.command("track.toggle_arm", 0), r) &&
                       r.result == DispatchResult::Ok,
                   "arming failed: " + r.message);
            EXPECT(s.await(rig_, s.command("transport.record"), r) &&
                       r.result == DispatchResult::Ok,
                   "record failed: " + r.message);
            EXPECT(s.until(rig_,
                           [&]() { return v.transport().state == TransportState::Recording; }),
                   "the state block never showed the take running");
            EXPECT(s.await(rig_, s.command("transport.toggle_play"), r) &&
                       r.result == DispatchResult::Ok,
                   "toggle_play during a take failed: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       const TransportSnapshot t = v.transport();
                       return t.state == TransportState::Stopped && t.take == take + 1;
                   }),
                   "toggle_play did not close the take and announce the next number");
            EXPECT(s.await(rig_, s.command("track.toggle_arm", 0), r) &&
                       r.result == DispatchResult::Ok,
                   "disarming failed: " + r.message);
            return ok();
        }
    };
    return C(rig, "a roll").go();
}

// Pro Tools' record-ready (ADR-0009 update of 2026-11-01): Record makes the
// transport ready and starts nothing; Play, or Space, then starts the take.
// Stop, a locate and a session open take it back, and it is refused with
// nothing armed and while rolling.
int check_record_ready(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            StateView& v = s.engine->state();
            const auto& impl = s.engine->hello().implemented_commands;
            EXPECT(std::find(impl.begin(), impl.end(), "transport.record_ready") != impl.end(),
                   "transport.record_ready is not announced");
            EXPECT(s.until(rig_, [&]() { return !v.transport().stale; }), "state is stale");
            const int32_t take = v.transport().take;
            const auto ready = [&]() {
                return (v.transport().transport_flags & kTransportRecordReady) != 0;
            };
            const auto press = [&](const char* id, CommandReply& r) {
                return s.await(rig_, s.command(id), r);
            };
            const auto make_ready = [&](CommandReply& r) {
                return press("transport.record_ready", r) && r.result == DispatchResult::Ok &&
                       s.until(rig_, ready);
            };
            CommandReply r;

            EXPECT(press("transport.record_ready", r), "no reply");
            EXPECT(r.result == DispatchResult::Failed && mentions(r.message, "no track is armed"),
                   "record-ready with nothing armed was not refused by name");
            EXPECT(s.next_publish(rig_) && !ready(), "a refused record-ready shows ready");

            EXPECT(s.await(rig_, s.command("track.toggle_arm", 0), r) &&
                       r.result == DispatchResult::Ok,
                   "arming failed: " + r.message);
            EXPECT(make_ready(r), "record-ready did not show: " + r.message);
            EXPECT(s.next_publish(rig_), "nothing published while ready");
            EXPECT(v.transport().state == TransportState::Stopped && v.transport().take == take,
                   "record-ready started a take");
            EXPECT(press("transport.record_ready", r) && r.result == DispatchResult::Ok,
                   "the second record-ready press failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return !ready(); }),
                   "the second record-ready press did not take it back");

            for (const char* cancel : {"transport.stop"}) {
                EXPECT(make_ready(r), "record-ready did not show: " + r.message);
                EXPECT(press(cancel, r) && r.result == DispatchResult::Ok,
                       std::string(cancel) + " failed: " + r.message);
                EXPECT(s.until(rig_, [&]() { return !ready(); }),
                       std::string(cancel) + " did not cancel record-ready");
                EXPECT(v.transport().state == TransportState::Stopped,
                       std::string(cancel) + " after record-ready moved the transport");
            }

            // A locate keeps it, as in Pro Tools (ADR-0009 update of
            // 2026-12-03): in the Qt window a marker, the counter and a
            // timeline click all arrive as transport.locate, and the
            // operator presses Record, clicks where the take starts, then
            // Play. Return to zero is a locate to 0. Nothing records until
            // Play; Stop still takes it back.
            for (const char* id : {"transport.locate", "transport.return_to_zero"}) {
                EXPECT(make_ready(r), "record-ready did not show: " + r.message);
                const char* argument = std::string(id) == "transport.locate" ? "0" : "";
                EXPECT(s.await(rig_, s.command(id, -1, argument), r) && r.result == DispatchResult::Ok,
                       std::string(id) + " failed: " + r.message);
                EXPECT(s.next_publish(rig_) && ready(), std::string(id) + " cancelled record-ready");
                EXPECT(v.transport().take == take && v.transport().state == TransportState::Stopped,
                       std::string(id) + " after record-ready moved the transport or started a take");
                EXPECT(press("transport.stop", r) && r.result == DispatchResult::Ok &&
                           s.until(rig_, [&]() { return !ready(); }),
                       "stop after " + std::string(id) + " did not cancel record-ready");
            }
            // Go to end, rewind and fast forward shuttle or jump past the
            // material: they still take it back once an engine announces
            // them.
            const auto announced = [&impl](const char* id) {
                return std::find(impl.begin(), impl.end(), id) != impl.end();
            };
            struct Move {
                const char* id;
                const char* argument;
            };
            for (const Move m : {Move{"transport.go_to_end", ""},
                                 Move{"transport.rewind", ""},
                                 Move{"transport.fast_forward", ""}}) {
                if (!announced(m.id)) continue;
                EXPECT(make_ready(r), "record-ready did not show: " + r.message);
                EXPECT(s.await(rig_, s.command(m.id, -1, m.argument), r) &&
                           r.result == DispatchResult::Ok,
                       std::string(m.id) + " failed: " + r.message);
                EXPECT(s.until(rig_, [&]() { return !ready(); }),
                       std::string(m.id) + " did not cancel record-ready");
                EXPECT(v.transport().take == take,
                       std::string(m.id) + " after record-ready started a take");
                // Rewind and fast forward may shuttle; nothing records.
                EXPECT(press("transport.stop", r) && r.result == DispatchResult::Ok,
                       "stop after " + std::string(m.id) + " failed: " + r.message);
                EXPECT(s.until(rig_, [&]() { return v.transport().state == TransportState::Stopped; }),
                       std::string(m.id) + " left the transport moving");
            }
            // A nudge moves the selection, not the playhead (Pro Tools'
            // Nudge): the transport stays ready.
            for (const char* nudge : {"nudge.forward", "nudge.back"}) {
                if (!announced(nudge)) continue;
                EXPECT(make_ready(r), "record-ready did not show: " + r.message);
                EXPECT(press(nudge, r), "no reply to " + std::string(nudge));
                EXPECT(s.next_publish(rig_) && ready(),
                       std::string(nudge) + " cancelled record-ready");
                EXPECT(press("transport.stop", r) && r.result == DispatchResult::Ok &&
                           s.until(rig_, [&]() { return !ready(); }),
                       "stop after " + std::string(nudge) + " did not cancel record-ready");
            }

            // Per-session state: another session opens not ready.
            EXPECT(make_ready(r), "record-ready did not show: " + r.message);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }), "no snapshot");
            {
                std::string bytes;
                std::string error;
                model::WriteInfo info;
                info.written_by = "conformance";
                EXPECT(model::serialize(s.replica.current(), info, bytes, error), error);
                ModelRequest m;
                m.action = ModelAction::Load;
                m.op = wire::encode_load("", bytes);
                EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                       "the session was not opened: " + r.message);
                EXPECT(s.until(rig_, [&]() { return !ready(); }),
                       "record-ready survived opening a session");
            }
            if (!v.track(0).armed()) {
                EXPECT(s.await(rig_, s.command("track.toggle_arm", 0), r) &&
                           r.result == DispatchResult::Ok,
                       "arming after the open failed: " + r.message);
            }

            EXPECT(press("transport.play", r) && r.result == DispatchResult::Ok,
                   "play failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return v.transport().state == TransportState::Rolling; }),
                   "play did not roll");
            EXPECT(press("transport.record_ready", r), "no reply");
            EXPECT(r.result == DispatchResult::Failed && mentions(r.message, "stop first"),
                   "record-ready while rolling was not refused by name");
            EXPECT(s.next_publish(rig_) && !ready() &&
                       v.transport().state == TransportState::Rolling,
                   "a refused record-ready while rolling changed the transport");
            EXPECT(press("transport.stop", r) && r.result == DispatchResult::Ok,
                   "stop failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return v.transport().state == TransportState::Stopped; }),
                   "the roll did not stop");

            // Play, then Space: each starts the take, and the next number is
            // the one after.
            int32_t expect = v.transport().take;
            for (const char* play : {"transport.play", "transport.toggle_play"}) {
                EXPECT(make_ready(r), "record-ready did not show: " + r.message);
                EXPECT(press(play, r) && r.result == DispatchResult::Ok,
                       std::string(play) + " while ready failed: " + r.message);
                EXPECT(s.until(rig_, [&]() {
                           return v.transport().state == TransportState::Recording && !ready();
                       }),
                       std::string(play) + " while ready did not start the take");
                EXPECT(v.transport().take == expect, "the take is not the one announced");
                EXPECT(press("transport.record_ready", r) && r.result == DispatchResult::Ok,
                       "record-ready during a take failed: " + r.message);
                EXPECT(s.next_publish(rig_) &&
                           v.transport().state == TransportState::Recording && !ready(),
                       "record-ready during a take changed it");
                EXPECT(press("transport.toggle_play", r) && r.result == DispatchResult::Ok,
                       "stopping the take failed: " + r.message);
                EXPECT(s.until(rig_, [&]() {
                           const TransportSnapshot t = v.transport();
                           return t.state == TransportState::Stopped && t.take == expect + 1;
                       }),
                       "the take did not close and announce the next number");
                ++expect;
            }
            EXPECT(s.next_publish(rig_) && !ready(), "record-ready is back after the take");
            return ok();
        }
    };
    return C(rig, "record-ready").go();
}

// The click and the count-off (ADR-0020): both toggles are announced, each
// press is answered Ok and flips its flag on the state block, and neither
// touches the transport or the take number.
int check_click(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            StateView& v = s.engine->state();
            const auto& impl = s.engine->hello().implemented_commands;
            for (const char* id : {"transport.toggle_click", "transport.toggle_count_off",
                                   "monitor.toggle_mute", "monitor.toggle_dim",
                                   "monitor.toggle_mono", "monitor.toggle_low_latency"}) {
                EXPECT(std::find(impl.begin(), impl.end(), id) != impl.end(),
                       std::string(id) + " is not announced");
            }
            EXPECT(s.until(rig_, [&]() { return !v.transport().stale; }), "state is stale");
            const TransportSnapshot before = v.transport();
            EXPECT((before.transport_flags &
                    (kTransportClick | kTransportCountOff | kTransportMonitorMute |
                     kTransportMonitorDim | kTransportMonitorMono | kTransportLowLatency)) == 0,
                   "the click, the count-off or a monitor switch is on before anyone turned it on");
            for (const auto& toggle :
                 {std::make_pair("transport.toggle_click", kTransportClick),
                  std::make_pair("transport.toggle_count_off", kTransportCountOff),
                  std::make_pair("monitor.toggle_mute", kTransportMonitorMute),
                  std::make_pair("monitor.toggle_dim", kTransportMonitorDim),
                  std::make_pair("monitor.toggle_mono", kTransportMonitorMono),
                  std::make_pair("monitor.toggle_low_latency", kTransportLowLatency)}) {
                const char* const id = toggle.first;
                const uint32_t flag = toggle.second;
                for (const bool on : {true, false}) {
                    CommandReply r;
                    EXPECT(s.await(rig_, s.command(id), r) && r.result == DispatchResult::Ok,
                           std::string(id) + " failed: " + r.message);
                    EXPECT(s.until(rig_,
                                   [&]() {
                                       return ((v.transport().transport_flags & flag) != 0) == on;
                                   }),
                           std::string(id) + " did not turn its flag " + (on ? "on" : "off"));
                }
            }
            const TransportSnapshot after = v.transport();
            EXPECT(after.state == TransportState::Stopped && after.take == before.take,
                   "a toggle moved the transport or the take number");
            return ok();
        }
    };
    return C(rig, "the click, the count-off and the monitor switches").go();
}

// The round trip (ADR-0019, update of 2026-10-26): one Latency event stands
// from the start, with L, its source and the outputs the probe may use.
// latency.measure on the rig's cable finds the cable's figure and makes it
// L; one past the ports says NoPort and leaves L; a second one while one
// runs is refused, and so is a take; cancel says Cancelled and leaves L;
// latency.set makes L manual; measuring and setting are refused during a
// take.
int check_latency_probe(Rig& rig) {
    struct C : Check {
        using Check::Check;
        const EngineEvent* latest(Session& s) { return s.last_event(EventKind::Latency); }
        // Polls until the latest Latency event's status is no longer
        // Measuring; the real probe takes about 1.5 s.
        bool settled(Session& s) {
            for (int round = 0; round < 4; ++round) {
                if (s.until(rig_, [&]() {
                        const EngineEvent* e = latest(s);
                        return e != nullptr &&
                               latency_status(e->flags) != LatencyStatus::Measuring;
                    })) {
                    return true;
                }
            }
            return false;
        }
        // A take is answered when its gate opens: the window resident and
        // the audio thread past the locate. Under a sanitizer on a loaded
        // machine that outlasts one await, so it is awaited the way
        // settled() waits for the probe; a reply that never comes still fails.
        bool await_take(Session& s, uint64_t seq, CommandReply& out) {
            for (int round = 0; round < 4; ++round) {
                if (s.await(rig_, seq, out)) return true;
            }
            return false;
        }
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            const auto& impl = s.engine->hello().implemented_commands;
            for (const char* id : {"latency.measure", "latency.cancel", "latency.set"}) {
                EXPECT(std::find(impl.begin(), impl.end(), id) != impl.end(),
                       std::string(id) + " is not announced");
            }
            EXPECT(s.until(rig_, [&]() { return latest(s) != nullptr; }),
                   "no Latency event stands at connect");
            EXPECT(latency_source(latest(s)->flags) == LatencySource::None &&
                       latency_status(latest(s)->flags) == LatencyStatus::Idle &&
                       latest(s)->frame == 0,
                   "a fresh engine's round trip is not 0 with no source");
            EXPECT(latest(s)->insert >= 2, "the probe may use fewer than the two monitor outputs");
            const uint64_t outputs = latest(s)->insert;
            CommandReply r;

            EXPECT(s.await(rig_, s.command("latency.measure", -1, "two"), r) &&
                       r.result == DispatchResult::Failed && mentions(r.message, "OUT:IN"),
                   "a measurement with no ports was not refused by name: " + r.message);
            EXPECT(s.await(rig_, s.command("latency.cancel"), r) &&
                       r.result == DispatchResult::Failed,
                   "cancel with nothing running was not refused");

            uint32_t out = 0, in = 0, frames = 0;
            const bool cable = rig_.latency_cable(out, in, frames);
            if (cable) {
                const std::string pair = std::to_string(out) + ":" + std::to_string(in);
                EXPECT(s.await(rig_, s.command("latency.measure", -1, pair), r) &&
                           r.result == DispatchResult::Ok,
                       "latency.measure on the cable failed: " + r.message);
                EXPECT(latency_status(latest(s)->flags) == LatencyStatus::Measuring,
                       "no Measuring event before the reply");
                EXPECT(s.await(rig_, s.command("latency.measure", -1, pair), r) &&
                           r.result == DispatchResult::Failed && mentions(r.message, "already"),
                       "a second measurement was not refused: " + r.message);
                EXPECT(s.await(rig_, s.command("latency.set", -1, "100"), r) &&
                           r.result == DispatchResult::Failed,
                       "latency.set while measuring was not refused");
                // No take starts while the probe owns an output; refused
                // before the arming check, so no track need be armed.
                for (const char* id :
                     {"transport.record", "transport.toggle_record", "transport.punch"}) {
                    EXPECT(s.await(rig_, s.command(id), r) && r.result == DispatchResult::Failed &&
                               mentions(r.message, "latency measurement"),
                           std::string(id) + " while measuring was not refused: " + r.message);
                }
                // A loop take starts through the same commands, so with loop
                // record on and a range it is refused the same way.
                EXPECT(s.await(rig_, s.command("transport.toggle_loop_record", -1, "48000-96000"),
                               r) &&
                           r.result == DispatchResult::Ok,
                       "toggle_loop_record while measuring failed: " + r.message);
                EXPECT(s.await(rig_, s.command("transport.record"), r) &&
                           r.result == DispatchResult::Failed &&
                           mentions(r.message, "latency measurement"),
                       "a loop take while measuring was not refused: " + r.message);
                EXPECT(s.await(rig_, s.command("transport.toggle_loop_record"), r) &&
                           r.result == DispatchResult::Ok,
                       "toggle_loop_record off failed: " + r.message);
                EXPECT(settled(s), "the measurement never ended");
                EXPECT(latency_status(latest(s)->flags) == LatencyStatus::Measured,
                       "the cable was not measured: " + latest(s)->text);
                EXPECT(latest(s)->frame == frames &&
                           latency_source(latest(s)->flags) == LatencySource::Measured,
                       "L is not the cable's " + std::to_string(frames) + " frames: " +
                           std::to_string(latest(s)->frame));
                EXPECT(mentions(latest(s)->text, std::to_string(frames).c_str()),
                       "the result does not give the figure");

                // Cancelled: L stays.
                EXPECT(s.await(rig_, s.command("latency.measure", -1, pair), r) &&
                           r.result == DispatchResult::Ok,
                       "a measurement after one ended failed: " + r.message);
                EXPECT(s.await(rig_, s.command("latency.cancel"), r) &&
                           r.result == DispatchResult::Ok,
                       "cancel failed: " + r.message);
                EXPECT(settled(s), "the cancel was never answered");
                EXPECT(latency_status(latest(s)->flags) == LatencyStatus::Cancelled &&
                           latest(s)->frame == frames &&
                           latency_source(latest(s)->flags) == LatencySource::Measured,
                       "a cancelled measurement moved L or its source");
            } else {
                std::printf("     (no cable on this rig: measuring it not checked)\n");
            }

            // A port the engine does not have: the probe says so, L stays.
            const uint64_t before = latest(s)->frame;
            const LatencySource source_before = latency_source(latest(s)->flags);
            const std::string past = std::to_string(outputs + 1) + ":1";
            EXPECT(s.await(rig_, s.command("latency.measure", -1, past), r) &&
                       r.result == DispatchResult::Ok,
                   "latency.measure past the outputs failed at once: " + r.message);
            EXPECT(settled(s), "the measurement past the ports never ended");
            EXPECT(latency_status(latest(s)->flags) == LatencyStatus::NoPort &&
                       latest(s)->frame == before &&
                       latency_source(latest(s)->flags) == source_before,
                   "a measurement past the ports did not say NoPort, or moved L");

            EXPECT(s.await(rig_, s.command("latency.set", -1, "321"), r) &&
                       r.result == DispatchResult::Ok,
                   "latency.set failed: " + r.message);
            EXPECT(latest(s)->frame == 321 &&
                       latency_source(latest(s)->flags) == LatencySource::Manual,
                   "latency.set did not make L 321 frames, manual");

            // During a take neither may change L.
            EXPECT(s.await(rig_, s.command("track.toggle_arm", 0), r) &&
                       r.result == DispatchResult::Ok,
                   "arming failed: " + r.message);
            EXPECT(await_take(s, s.command("transport.record"), r) &&
                       r.result == DispatchResult::Ok,
                   "record failed: " + r.message);
            EXPECT(s.await(rig_, s.command("latency.set", -1, "500"), r) &&
                       r.result == DispatchResult::Failed && mentions(r.message, "take"),
                   "latency.set during a take was not refused: " + r.message);
            EXPECT(s.await(rig_, s.command("latency.measure", -1, "1:1"), r) &&
                       r.result == DispatchResult::Failed && mentions(r.message, "take"),
                   "latency.measure during a take was not refused: " + r.message);
            EXPECT(s.await(rig_, s.command("transport.stop"), r), "stop was not answered");
            EXPECT(latest(s)->frame == 321, "a refused change moved L");
            return ok();
        }
    };
    return C(rig, "latency probe").go();
}

// Loop playback (transport.toggle_loop, ADR-0016 update "the loop on
// switch"): announced, off in a new session, and a session setting, so the
// replica sees each press before its reply. Turned on with the selection as
// its argument, the selection becomes the range; turned off, the range
// stays, and the next press turns it on over that range. A selection that
// is not a range is refused by name and changes nothing.
int check_loop_toggle(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            const auto& impl = s.engine->hello().implemented_commands;
            EXPECT(std::find(impl.begin(), impl.end(), "transport.toggle_loop") != impl.end(),
                   "transport.toggle_loop is not announced");
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }), "no snapshot");
            const auto transport = [&]() { return s.replica.current().settings.transport; };
            EXPECT(!transport().loop_playback, "loop playback is on in a new session");
            const int32_t take = s.engine->state().transport().take;
            CommandReply r;

            EXPECT(s.await(rig_, s.command("transport.toggle_loop", -1, "48000-96000"), r) &&
                       r.result == DispatchResult::Ok,
                   "toggle_loop with a selection failed: " + r.message);
            EXPECT(transport().loop_playback, "toggle_loop did not turn loop playback on");
            EXPECT(transport().loop[0] == 48000 && transport().loop[1] == 96000,
                   "the selection did not become the loop range");

            EXPECT(s.await(rig_, s.command("transport.toggle_loop"), r) &&
                       r.result == DispatchResult::Ok,
                   "toggle_loop off failed: " + r.message);
            EXPECT(!transport().loop_playback, "toggle_loop did not turn loop playback off");
            EXPECT(transport().loop[0] == 48000 && transport().loop[1] == 96000,
                   "turning loop playback off lost the range");

            EXPECT(s.await(rig_, s.command("transport.toggle_loop", -1, "96000-48000"), r),
                   "no reply to a backwards selection");
            EXPECT(r.result == DispatchResult::Failed && mentions(r.message, "A before B"),
                   "a backwards selection was not refused by name: " + r.message);
            EXPECT(!transport().loop_playback && transport().loop[0] == 48000,
                   "a refused toggle changed the document");

            EXPECT(s.await(rig_, s.command("transport.toggle_loop"), r) &&
                       r.result == DispatchResult::Ok,
                   "toggle_loop on again failed: " + r.message);
            EXPECT(transport().loop_playback && transport().loop[0] == 48000 &&
                       transport().loop[1] == 96000,
                   "toggle_loop with no selection did not loop the range it kept");
            EXPECT(s.await(rig_, s.command("transport.toggle_loop"), r) &&
                       r.result == DispatchResult::Ok,
                   "the last toggle_loop failed: " + r.message);
            EXPECT(s.engine->state().transport().state == TransportState::Stopped &&
                       s.engine->state().transport().take == take,
                   "a toggle moved the transport or the take number");
            return ok();
        }
    };
    return C(rig, "loop playback on and off").go();
}

// Loop record as a record mode (transport.toggle_loop_record, Pro Tools'
// Option+L) and Logic's Cycle (transport.toggle_cycle, C), ADR-0016 update
// "loop record as a record mode". Both announced; loop record is off in a
// new session and turns on and off apart from loop playback, taking the
// selection as the range as toggle_loop does. Cycle sets both modes
// together from loop playback's state and keeps a range already set, as
// Logic's C keeps the cycle area; with none, the selection becomes it, and
// with neither Cycle is refused. cycle_selection (Logic's Cmd+U) makes the
// selection the range and turns both on.
int check_loop_record_mode(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            const auto& impl = s.engine->hello().implemented_commands;
            for (const char* id : {"transport.toggle_loop_record", "transport.toggle_cycle",
                                   "transport.cycle_selection"}) {
                EXPECT(std::find(impl.begin(), impl.end(), id) != impl.end(),
                       std::string(id) + " is not announced");
            }
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }), "no snapshot");
            const auto transport = [&]() { return s.replica.current().settings.transport; };
            EXPECT(!transport().loop_record, "loop record is on in a new session");
            CommandReply r;

            // No range yet: Cycle with no selection is refused and turns
            // nothing on; with one, the selection becomes the range.
            EXPECT(s.await(rig_, s.command("transport.toggle_cycle"), r) &&
                       r.result != DispatchResult::Ok,
                   "toggle_cycle with no range and no selection was accepted");
            EXPECT(!transport().loop_playback && !transport().loop_record,
                   "a refused toggle_cycle turned a mode on");
            EXPECT(s.await(rig_, s.command("transport.cycle_selection"), r) &&
                       r.result != DispatchResult::Ok,
                   "cycle_selection with no selection was accepted");
            EXPECT(s.await(rig_, s.command("transport.toggle_cycle", -1, "24000-36000"), r) &&
                       r.result == DispatchResult::Ok,
                   "toggle_cycle with a selection and no range failed: " + r.message);
            EXPECT(transport().loop_playback && transport().loop_record &&
                       transport().loop[0] == 24000 && transport().loop[1] == 36000,
                   "toggle_cycle did not make the selection the range when none was set");
            EXPECT(s.await(rig_, s.command("transport.toggle_cycle"), r) &&
                       r.result == DispatchResult::Ok && !transport().loop_playback &&
                       !transport().loop_record,
                   "toggle_cycle off failed: " + r.message);

            EXPECT(s.await(rig_, s.command("transport.toggle_loop_record", -1, "48000-96000"), r) &&
                       r.result == DispatchResult::Ok,
                   "toggle_loop_record with a selection failed: " + r.message);
            EXPECT(transport().loop_record && !transport().loop_playback,
                   "toggle_loop_record did not turn loop record alone on");
            EXPECT(transport().loop[0] == 48000 && transport().loop[1] == 96000,
                   "the selection did not become the loop range");
            EXPECT(s.await(rig_, s.command("transport.toggle_loop_record", -1, "96000-48000"), r),
                   "no reply to a backwards selection");
            EXPECT(r.result == DispatchResult::Ok && !transport().loop_record &&
                       transport().loop[0] == 48000,
                   "turning loop record off read the selection: " + r.message);

            // Cycle on: both modes, over the kept range, whatever the
            // selection.
            EXPECT(s.await(rig_, s.command("transport.toggle_cycle", -1, "1000-2000"), r) &&
                       r.result == DispatchResult::Ok,
                   "toggle_cycle failed: " + r.message);
            EXPECT(transport().loop_playback && transport().loop_record &&
                       transport().loop[0] == 48000 && transport().loop[1] == 96000,
                   "toggle_cycle did not turn both modes on over the kept range");
            // Loop record off alone, then Cycle off: both off, from loop
            // playback's state.
            EXPECT(s.await(rig_, s.command("transport.toggle_loop_record"), r) &&
                       r.result == DispatchResult::Ok && !transport().loop_record &&
                       transport().loop_playback,
                   "toggle_loop_record off did not leave loop playback alone");
            EXPECT(s.await(rig_, s.command("transport.toggle_cycle"), r) &&
                       r.result == DispatchResult::Ok,
                   "toggle_cycle off failed: " + r.message);
            EXPECT(!transport().loop_playback && !transport().loop_record &&
                       transport().loop[0] == 48000,
                   "toggle_cycle off did not turn both modes off and keep the range");
            // Cmd+U: the selection becomes the range, both on; again with
            // Cycle on, the range moves and Cycle stays on.
            const struct {
                const char* sel;
                int64_t from, to;
            } areas[] = {{"1000-2000", 1000, 2000}, {"3000-5000", 3000, 5000}};
            for (const auto& a : areas) {
                EXPECT(s.await(rig_, s.command("transport.cycle_selection", -1, a.sel), r) &&
                           r.result == DispatchResult::Ok,
                       "cycle_selection failed: " + r.message);
                EXPECT(transport().loop_playback && transport().loop_record &&
                           transport().loop[0] == a.from && transport().loop[1] == a.to,
                       std::string("cycle_selection did not set the range to ") + a.sel +
                           " with both modes on");
            }
            return ok();
        }
    };
    return C(rig, "loop record as a record mode, and cycle").go();
}

// The punch range and the rolls at the authority (ADR-0016, update
// "transport settings at the authority"): each command edits its one field
// on the engine's document, so the others stay as the engine holds them;
// punch_selection takes the selection, required, and is refused with loop
// record on (C3). While a take is open, a punch range change is refused,
// from these commands or from a SetSettings sent through a stale overlay,
// so the saved range is the one the take used; the rolls still change.
int check_punch_and_rolls(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            StateView& v = s.engine->state();
            const auto& impl = s.engine->hello().implemented_commands;
            for (const char* id : {"transport.punch_selection", "transport.clear_punch",
                                   "transport.set_pre_roll", "transport.set_post_roll"}) {
                EXPECT(std::find(impl.begin(), impl.end(), id) != impl.end(),
                       std::string(id) + " is not announced");
            }
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }), "no snapshot");
            const auto transport = [&]() { return s.replica.current().settings.transport; };
            const auto punch_is = [&](model::Frames a, model::Frames b) {
                return transport().punch[0] == a && transport().punch[1] == b;
            };
            CommandReply r;

            EXPECT(s.await(rig_, s.command("transport.punch_selection"), r) &&
                       r.result != DispatchResult::Ok && mentions(r.message, "no selection"),
                   "punch_selection with no selection was not refused by name: " + r.message);
            EXPECT(s.await(rig_, s.command("transport.punch_selection", -1, "48000-96000"), r) &&
                       r.result == DispatchResult::Ok,
                   "punch_selection failed: " + r.message);
            EXPECT(punch_is(48000, 96000), "the selection did not become the punch range");

            // One field each: a roll leaves the punch range and the loop
            // where the engine has them.
            EXPECT(s.await(rig_, s.command("transport.cycle_selection", -1, "1000-2000"), r) &&
                       r.result == DispatchResult::Ok,
                   "cycle_selection failed: " + r.message);
            EXPECT(s.await(rig_, s.command("transport.toggle_cycle"), r) &&
                       r.result == DispatchResult::Ok,
                   "toggle_cycle off failed: " + r.message);
            EXPECT(s.await(rig_, s.command("transport.set_pre_roll", -1, "24000"), r) &&
                       r.result == DispatchResult::Ok,
                   "set_pre_roll failed: " + r.message);
            EXPECT(s.await(rig_, s.command("transport.set_post_roll", -1, "12000"), r) &&
                       r.result == DispatchResult::Ok,
                   "set_post_roll failed: " + r.message);
            EXPECT(transport().pre_roll == 24000 && transport().post_roll == 12000,
                   "the rolls were not set");
            EXPECT(punch_is(48000, 96000) && transport().loop[0] == 1000 &&
                       transport().loop[1] == 2000,
                   "a roll command moved another field");
            for (const char* bad : {"", "-1", "1.5"}) {
                EXPECT(s.await(rig_, s.command("transport.set_post_roll", -1, bad), r) &&
                           r.result != DispatchResult::Ok,
                       std::string("set_post_roll \"") + bad + "\" was accepted");
            }
            EXPECT(transport().post_roll == 12000, "a refused roll changed the post-roll");
            // Up to 60 s at the session's rate, whichever interface sends
            // it: the Qt field's bound is not the only one.
            const uint64_t most = static_cast<uint64_t>(model::kMaxRollSeconds) *
                                  s.replica.current().settings.sample_rate;
            const std::string at_most = std::to_string(most);
            const std::string past = std::to_string(most + 1);
            EXPECT(s.await(rig_, s.command("transport.set_post_roll", -1, at_most), r) &&
                       r.result == DispatchResult::Ok &&
                       transport().post_roll == static_cast<model::Frames>(most),
                   "a post-roll of exactly 60 s was refused: " + r.message);
            EXPECT(s.await(rig_, s.command("transport.set_pre_roll", -1, past), r) &&
                       r.result != DispatchResult::Ok && mentions(r.message, "60 seconds"),
                   "a pre-roll past 60 s was not refused by name: " + r.message);
            EXPECT(transport().pre_roll == 24000, "a refused pre-roll changed the pre-roll");

            EXPECT(s.await(rig_, s.command("transport.clear_punch"), r) &&
                       r.result == DispatchResult::Ok,
                   "clear_punch failed: " + r.message);
            EXPECT(punch_is(0, 0), "clear_punch left a range");
            EXPECT(s.await(rig_, s.command("transport.clear_punch"), r) &&
                       r.result != DispatchResult::Ok && mentions(r.message, "no punch range"),
                   "clearing no punch range was not refused by name: " + r.message);

            // A take open (a straight one: no punch range ends it): the
            // punch range stays as it started it, whoever asks. The rolls
            // are in no take file, so they still change.
            EXPECT(s.await(rig_, s.command("track.toggle_arm", 0), r) &&
                       r.result == DispatchResult::Ok,
                   "arming failed: " + r.message);
            EXPECT(s.await(rig_, s.command("transport.record"), r) &&
                       r.result == DispatchResult::Ok,
                   "record failed: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       return v.transport().state == TransportState::Recording;
                   }),
                   "the state block never showed the take");
            EXPECT(s.await(rig_, s.command("transport.punch_selection", -1, "1000-2000"), r) &&
                       r.result != DispatchResult::Ok &&
                       mentions(r.message, "a take is recording"),
                   "punch_selection during a take was not refused by name: " + r.message);
            model::SetSettings stale;
            stale.settings = s.replica.current().settings;
            stale.settings.transport.punch = {{1000, 2000}};
            ModelRequest m;
            std::string error;
            EXPECT(model::encode_operation(stale, m.op, error), error);
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result != DispatchResult::Ok &&
                       mentions(r.message, "the punch range"),
                   "a SetSettings moving the punch range during a take was accepted: " +
                       r.message);
            EXPECT(punch_is(0, 0), "a refusal during the take changed the punch range");
            EXPECT(s.await(rig_, s.command("transport.set_post_roll", -1, "6000"), r) &&
                       r.result == DispatchResult::Ok && transport().post_roll == 6000,
                   "set_post_roll during a take failed: " + r.message);
            EXPECT(s.await(rig_, s.command("transport.stop"), r) &&
                       r.result == DispatchResult::Ok,
                   "stop failed: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       return v.transport().state == TransportState::Stopped;
                   }),
                   "the take did not stop");
            EXPECT(s.await(rig_, s.command("track.toggle_arm", 0), r) &&
                       r.result == DispatchResult::Ok,
                   "disarming failed: " + r.message);

            // C3: with loop record on, no punch range.
            EXPECT(s.await(rig_, s.command("transport.toggle_loop_record"), r) &&
                       r.result == DispatchResult::Ok,
                   "toggle_loop_record failed: " + r.message);
            EXPECT(s.await(rig_, s.command("transport.punch_selection", -1, "48000-96000"), r) &&
                       r.result != DispatchResult::Ok && mentions(r.message, "loop record is on"),
                   "punch_selection with loop record on was not refused: " + r.message);
            EXPECT(punch_is(0, 0), "a refused punch_selection set a range");
            EXPECT(s.await(rig_, s.command("transport.toggle_loop_record"), r) &&
                       r.result == DispatchResult::Ok,
                   "toggle_loop_record off failed: " + r.message);
            return ok();
        }
    };
    return C(rig, "punch range and rolls at the authority").go();
}

// transport.locate (marker recall): stopped, the playhead moves to the
// frame and stays; rolling, it jumps there and the roll goes on; a frame
// that is not one, and any locate during a take, is refused by name.
int check_locate(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            StateView& v = s.engine->state();
            const auto& impl = s.engine->hello().implemented_commands;
            EXPECT(std::find(impl.begin(), impl.end(), "transport.locate") != impl.end(),
                   "transport.locate is not announced");
            EXPECT(s.until(rig_, [&]() { return !v.transport().stale; }), "state is stale");
            const uint64_t rate = s.engine->hello().sample_rate;
            const int32_t take = v.transport().take;
            CommandReply r;

            const uint64_t stopped_at = 3ull * rate + 17;
            EXPECT(s.await(rig_, s.command("transport.locate", -1, std::to_string(stopped_at)), r) &&
                       r.result == DispatchResult::Ok,
                   "locate while stopped failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return v.transport().playhead == stopped_at; }),
                   "locate did not move the playhead to the frame");
            EXPECT(s.next_publish(rig_), "nothing published after the locate");
            EXPECT(v.transport().state == TransportState::Stopped &&
                       v.transport().playhead == stopped_at,
                   "a locate while stopped started the transport or did not hold");

            EXPECT(s.await(rig_, s.command("transport.play"), r) &&
                       r.result == DispatchResult::Ok,
                   "play failed: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       const TransportSnapshot t = v.transport();
                       return t.state == TransportState::Rolling && t.playhead > stopped_at;
                   }),
                   "the roll did not start from the located frame");
            const uint64_t rolling_at = 60ull * rate;
            EXPECT(s.await(rig_, s.command("transport.locate", -1, std::to_string(rolling_at)), r) &&
                       r.result == DispatchResult::Ok,
                   "locate while rolling failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return v.transport().playhead >= rolling_at; }),
                   "locate while rolling did not jump to the frame");
            EXPECT(v.transport().state == TransportState::Rolling, "locate while rolling stopped the roll");
            const uint64_t jumped = v.transport().playhead;
            EXPECT(s.until(rig_, [&]() { return v.transport().playhead > jumped; }),
                   "the roll did not go on after the locate");
            EXPECT(s.await(rig_, s.command("transport.stop"), r) &&
                       r.result == DispatchResult::Ok,
                   "stop failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return v.transport().state == TransportState::Stopped; }),
                   "the roll did not stop");

            for (const char* bad : {"-1", "", "abc", "281474976710657"}) {
                EXPECT(s.await(rig_, s.command("transport.locate", -1, bad), r) &&
                           r.result == DispatchResult::Failed && !r.message.empty(),
                       std::string("locate to \"") + bad + "\" was not refused by name");
            }

            EXPECT(s.await(rig_, s.command("track.toggle_arm", 0), r) &&
                       r.result == DispatchResult::Ok,
                   "arming failed: " + r.message);
            EXPECT(s.await(rig_, s.command("transport.record"), r) &&
                       r.result == DispatchResult::Ok,
                   "record failed: " + r.message);
            EXPECT(s.until(rig_,
                           [&]() { return v.transport().state == TransportState::Recording; }),
                   "the state block never showed the take running");
            EXPECT(s.await(rig_, s.command("transport.locate", -1, "0"), r) &&
                       r.result == DispatchResult::Failed &&
                       r.message.find("take") != std::string::npos,
                   "locate during a take was not refused by name: " + r.message);
            EXPECT(v.transport().state == TransportState::Recording, "a refused locate ended the take");
            EXPECT(s.await(rig_, s.command("transport.stop"), r) &&
                       r.result == DispatchResult::Ok,
                   "stop failed: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       const TransportSnapshot t = v.transport();
                       return t.state == TransportState::Stopped && t.take == take + 1;
                   }),
                   "the take did not close");
            EXPECT(s.await(rig_, s.command("track.toggle_arm", 0), r) &&
                       r.result == DispatchResult::Ok,
                   "disarming failed: " + r.message);
            EXPECT(s.await(rig_, s.command("transport.return_to_zero"), r) &&
                       r.result == DispatchResult::Ok,
                   "return to zero failed: " + r.message);
            return ok();
        }
    };
    return C(rig, "locate").go();
}

// transport.punch, on the fly: while rolling it punches in, and during the
// take it punches out with the transport still rolling, the next take
// number announced; a second punch in opens that take.
int check_punch_on_the_fly(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            StateView& v = s.engine->state();
            const auto& impl = s.engine->hello().implemented_commands;
            EXPECT(std::find(impl.begin(), impl.end(), "transport.punch") != impl.end(),
                   "transport.punch is not announced");
            CommandReply r;
            EXPECT(s.await(rig_, s.command("track.toggle_arm", 0), r) &&
                       r.result == DispatchResult::Ok,
                   "arming failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return !v.transport().stale; }), "state is stale");
            const int32_t take = v.transport().take;
            EXPECT(s.await(rig_, s.command("transport.play"), r) &&
                       r.result == DispatchResult::Ok,
                   "play failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return v.transport().state == TransportState::Rolling; }),
                   "the state block never showed a roll");

            EXPECT(s.await(rig_, s.command("transport.punch"), r), "no reply to the punch in");
            EXPECT(r.result == DispatchResult::Ok, "punch in failed: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       const TransportSnapshot t = v.transport();
                       return t.state == TransportState::Recording && t.take == take;
                   }),
                   "the punch in did not start the announced take");

            EXPECT(s.await(rig_, s.command("transport.punch"), r), "no reply to the punch out");
            EXPECT(r.result == DispatchResult::Ok, "punch out failed: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       const TransportSnapshot t = v.transport();
                       return t.state == TransportState::Rolling && t.take == take + 1;
                   }),
                   "the punch out stopped the transport or did not announce the next take");
            const uint64_t rolled = v.transport().playhead;
            EXPECT(s.until(rig_, [&]() { return v.transport().playhead > rolled; }),
                   "the playhead did not advance after the punch out");

            EXPECT(s.await(rig_, s.command("transport.punch"), r) &&
                       r.result == DispatchResult::Ok,
                   "the second punch in failed: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       const TransportSnapshot t = v.transport();
                       return t.state == TransportState::Recording && t.take == take + 1;
                   }),
                   "the second punch in did not open the next take");

            EXPECT(s.await(rig_, s.command("transport.stop"), r) &&
                       r.result == DispatchResult::Ok,
                   "stop failed: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       const TransportSnapshot t = v.transport();
                       return t.state == TransportState::Stopped && t.take == take + 2;
                   }),
                   "stop did not close the second take");

            // A punch range set (PUNCH lit) keeps the take inside it: past
            // B the punch is refused by name and the roll goes on.
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }), "no snapshot");
            const auto set_punch = [&](model::Frames a, model::Frames b) {
                model::SetSettings set;
                set.settings = s.replica.current().settings;
                set.settings.transport.punch = {{a, b}};
                ModelRequest m;
                std::string error;
                CommandReply sr;
                return model::encode_operation(set, m.op, error) &&
                       s.await(rig_, s.engine->submit(m), sr) && sr.result == DispatchResult::Ok;
            };
            EXPECT(set_punch(1, 2), "the punch range was refused");
            EXPECT(s.await(rig_, s.command("transport.play"), r) &&
                       r.result == DispatchResult::Ok,
                   "play failed: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       const TransportSnapshot t = v.transport();
                       return t.state == TransportState::Rolling && t.playhead > 2;
                   }),
                   "the state block never showed a roll past the range");
            EXPECT(s.await(rig_, s.command("transport.punch"), r), "no reply to the late punch");
            EXPECT(r.result == DispatchResult::Failed && mentions(r.message, "before the playhead"),
                   "a punch past the range was not refused by name: " + r.message);
            EXPECT(s.next_publish(rig_), "nothing published after the refusal");
            EXPECT(v.transport().state == TransportState::Rolling && v.transport().take == take + 2,
                   "the refused punch stopped the roll or used a take number");
            EXPECT(s.await(rig_, s.command("transport.stop"), r) &&
                       r.result == DispatchResult::Ok,
                   "stop failed: " + r.message);
            EXPECT(set_punch(0, 0), "clearing the punch range was refused");
            EXPECT(s.await(rig_, s.command("track.toggle_arm", 0), r) &&
                       r.result == DispatchResult::Ok,
                   "disarming failed: " + r.message);
            return ok();
        }
    };
    return C(rig, "punch on the fly").go();
}

int check_parameters(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            StateView& v = s.engine->state();
            ParameterChange p;
            p.track = 0;
            p.param = ParamId::Gain;
            p.value = 0.5f;
            CommandReply r;
            EXPECT(s.await(rig_, s.engine->send(p), r) && r.result == DispatchResult::Ok,
                   "a gain change failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return v.track(0).gain == 0.5f; }),
                   "the state block never showed the gain");
            p.track = s.engine->hello().track_count;
            EXPECT(s.await(rig_, s.engine->send(p), r) && r.result == DispatchResult::Failed,
                   "a gain on a track that does not exist was accepted");
            p.track = 0;
            p.value = std::numeric_limits<float>::quiet_NaN();
            EXPECT(s.await(rig_, s.engine->send(p), r) && r.result == DispatchResult::Failed,
                   "a NaN gain was accepted");
            EXPECT(s.next_publish(rig_), "nothing published after the refusals");
            EXPECT(v.track(0).gain == 0.5f, "a refused gain changed the track");
            return ok();
        }
    };
    return C(rig, "parameter changes").go();
}

// The document's mix is what the faders hold: a SetMix moves the track's
// gain and mute, a ride sent as a ParameterChange outlives an unrelated
// edit, and a Snapshot (here a Resync) puts the document's values back,
// so a ride a lost link stranded does not stay (ADR-0009 §4 item 3). An
// engine track the document no longer has keeps its fader and mute.
int check_mix(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }),
                   "no snapshot after connect: " + s.replica_error);
            StateView& v = s.engine->state();
            const model::TrackMix* before =
                s.replica.current().mix.find(s.replica.current().edit->tracks[0]->id);
            EXPECT(before != nullptr, "track 1 has no mix");
            model::SetMix set{*before};
            set.mix.gain_db = -6.0f;
            set.mix.mute = true;
            const float doc_gain = static_cast<float>(std::pow(10.0, -6.0 / 20.0));
            const auto at_doc = [&]() {
                const TrackSnapshot t = v.track(0);
                return std::fabs(t.gain - doc_gain) < 1e-5f && t.muted();
            };
            ModelRequest m;
            m.action = ModelAction::Apply;
            std::string error;
            EXPECT(model::encode_operation(set, m.op, error), error);
            CommandReply r;
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                   "SetMix was refused: " + r.message);
            EXPECT(s.until(rig_, at_doc), "the state block does not show the document's mix");

            ParameterChange p;
            p.track = 0;
            p.value = 0.5f;
            EXPECT(s.await(rig_, s.engine->send(p), r) && r.result == DispatchResult::Ok,
                   "a gain change failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return v.track(0).gain == 0.5f; }),
                   "the state block never showed the ride");
            model::AddMarker add;
            add.marker.id = s.replica.current().next_id;
            add.marker.name = "Ride";
            EXPECT(model::encode_operation(add, m.op, error), error);
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                   "a marker was refused: " + r.message);
            EXPECT(s.next_publish(rig_), "nothing published after the marker");
            EXPECT(v.track(0).gain == 0.5f, "an unrelated edit snapped the ride back");

            m.action = ModelAction::Resync;
            m.op.clear();
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                   "resync failed");
            EXPECT(s.until(rig_, at_doc), "a resync left the ride's gain in place");

            // A session without the last track: that engine track keeps its
            // fader and mute, since until the plan swap the old plan still
            // plays it there, and a muted track must not come up at unity.
            const uint32_t last = document_tracks(s.engine->hello()) - 1;
            const model::Id last_id = s.replica.current().edit->tracks[last]->id;
            model::SetMix quiet{*s.replica.current().mix.find(last_id)};
            quiet.mix.gain_db = -6.0f;
            quiet.mix.mute = true;
            m.action = ModelAction::Apply;
            EXPECT(model::encode_operation(quiet, m.op, error), error);
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                   "SetMix was refused: " + r.message);
            const auto last_quiet = [&]() {
                const TrackSnapshot t = v.track(last);
                return std::fabs(t.gain - doc_gain) < 1e-5f && t.muted();
            };
            EXPECT(s.until(rig_, last_quiet), "the last track's mix was not applied");
            model::Snapshot fewer = s.replica.current();
            auto edit = std::make_shared<model::EditState>(*fewer.edit);
            edit->tracks.pop_back();
            fewer.edit = edit;
            model::WriteInfo info;
            info.written_by = "conformance";
            EXPECT(model::serialize(fewer, info, m.op, error), error);
            m.op = wire::encode_load("", m.op);
            m.action = ModelAction::Load;
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                   "a session one track short was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       return s.replica.synced() &&
                              s.replica.current().edit->tracks.size() == last;
                   }),
                   "no snapshot of the shorter session: " + s.replica_error);
            EXPECT(s.next_publish(rig_), "nothing published after the load");
            EXPECT(last_quiet(), "a track the session no longer has lost its mute or fader");
            return ok();
        }
    };
    return C(rig, "the mix follows the document").go();
}

// Pro Tools' TrackInput: a track the document puts in Input mode shows it
// in the state block, which is what the engine does with it, and back on
// Auto it does not. A session loaded with a track in Input mode keeps it,
// in the replica and on the engine.
int check_input_monitor(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }),
                   "no snapshot after connect: " + s.replica_error);
            StateView& v = s.engine->state();
            const model::Id id = s.replica.current().edit->tracks[0]->id;
            const model::TrackMix* before = s.replica.current().mix.find(id);
            EXPECT(before != nullptr, "track 1 has no mix");
            EXPECT(before->monitor == model::MonitorMode::Auto, "track 1 does not start on Auto");
            EXPECT(s.next_publish(rig_), "nothing published after connect");
            EXPECT(!v.track(0).input_monitor(), "an Auto track is shown in Input mode");

            model::SetMix set{*before};
            set.mix.monitor = model::MonitorMode::Input;
            ModelRequest m;
            m.action = ModelAction::Apply;
            std::string error;
            EXPECT(model::encode_operation(set, m.op, error), error);
            CommandReply r;
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                   "SetMix to Input was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() { return v.track(0).input_monitor(); }),
                   "the state block does not show track 1 in Input mode");
            EXPECT(!v.track(1).input_monitor(), "track 2 followed track 1 into Input mode");

            set.mix.monitor = model::MonitorMode::Auto;
            EXPECT(model::encode_operation(set, m.op, error), error);
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                   "SetMix back to Auto was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() { return !v.track(0).input_monitor(); }),
                   "track 1 stayed in Input mode back on Auto");

            model::Snapshot saved = s.replica.current();
            for (auto& t : saved.mix.tracks) {
                if (t.track == id) t.monitor = model::MonitorMode::Input;
            }
            model::WriteInfo info;
            info.written_by = "conformance";
            EXPECT(model::serialize(saved, info, m.op, error), error);
            m.op = wire::encode_load("", m.op);
            m.action = ModelAction::Load;
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                   "a session with a track in Input mode was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       const model::TrackMix* t = s.replica.current().mix.find(id);
                       return s.replica.synced() && t != nullptr &&
                              t->monitor == model::MonitorMode::Input;
                   }),
                   "the loaded session lost track 1's Input mode: " + s.replica_error);
            EXPECT(s.until(rig_, [&]() { return v.track(0).input_monitor(); }),
                   "the engine does not monitor track 1's input after the load");

            m.action = ModelAction::Apply;
            EXPECT(model::encode_operation(set, m.op, error), error);
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                   "SetMix back to Auto was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() { return !v.track(0).input_monitor(); }),
                   "track 1 stayed in Input mode after the load");
            return ok();
        }
    };
    return C(rig, "input monitor mode").go();
}

// ADR-0009 update 2026-10-14: several operations as one. One reply, one
// update, one undo step; a member refused halfway refuses the whole of it,
// naming the member, and sends nothing.
int check_compound(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }),
                   "no snapshot after connect: " + s.replica_error);
            const model::Snapshot before = s.replica.current();
            const model::Id track = before.edit->tracks[0]->id;
            const std::string name = before.edit->tracks[0]->name;

            model::Compound c;
            c.label = "Paste";
            c.ops = {model::AddMarker{model::Marker{before.next_id, 4800, "A", 0}},
                     model::AddMarker{model::Marker{before.next_id + 1, 9600, "B", 0}},
                     model::SetTrackName{track, "Lead"}};
            ModelRequest m;
            m.action = ModelAction::Apply;
            std::string error;
            EXPECT(model::encode_operation(model::Operation{c}, m.op, error), error);
            const std::size_t updates = s.inbox.model.size();
            CommandReply r;
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                   "a valid compound was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() { return s.inbox.model.size() == updates + 1; }),
                   "no update for the compound: " + s.replica_error);
            EXPECT(s.inbox.model.back().kind == ModelUpdateKind::Op, "not one Op update");
            EXPECT(s.replica.current().revision == before.revision + 1,
                   "a compound is not one revision");
            EXPECT(s.replica.current().edit->markers->markers.size() == 2 &&
                       s.replica.current().edit->tracks[0]->name == "Lead",
                   "the replica does not hold every member");

            // One undo takes the whole of it back.
            m.action = ModelAction::Undo;
            m.op.clear();
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                   "undo failed");
            EXPECT(s.until(rig_, [&]() { return s.inbox.model.size() == updates + 2; }),
                   "no update for the undo");
            EXPECT(s.inbox.model.back().kind == ModelUpdateKind::Undo &&
                       s.inbox.model.back().label == "Paste",
                   "the undo does not name the compound it undid");
            EXPECT(s.replica.current().edit->markers->markers.empty() &&
                       s.replica.current().edit->tracks[0]->name == name,
                   "one undo did not take the compound back");

            // Refused at its second member: nothing applied, nothing sent.
            const model::Snapshot here = s.replica.current();
            model::Compound bad;
            bad.ops = {model::SetTrackName{track, "Half"}, model::RemoveMarker{999999}};
            m.action = ModelAction::Apply;
            EXPECT(model::encode_operation(model::Operation{bad}, m.op, error), error);
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Failed,
                   "a compound with a bad member was accepted");
            EXPECT(mentions(r.message, "operation 2 of 2 (RemoveMarker)"),
                   "the refusal does not name the member");
            EXPECT(s.next_publish(rig_), "nothing published after the refusal");
            EXPECT(s.inbox.model.size() == updates + 2, "a refused compound sent an update");
            EXPECT(s.replica.current() == here, "a refused compound changed the replica");
            return ok();
        }
    };
    return C(rig, "compound operations").go();
}

// Sends and aux buses (ADR-0022, protocol 27): a bus and a send cross as
// operations and every replica holds them; a send that would close a loop
// through the buses is refused, saying so, and changes nothing; a send's
// values are not an undo step, and undo takes the last send away.
int check_sends(Rig& rig) {
    struct C : Check {
        using Check::Check;

        bool apply(Session& s, const model::Operation& op, CommandReply& r) {
            ModelRequest m;
            m.action = ModelAction::Apply;
            std::string error;
            if (!model::encode_operation(op, m.op, error)) return false;
            return s.await(rig_, s.engine->submit(m), r);
        }

        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }),
                   "no snapshot after connect: " + s.replica_error);
            const model::Snapshot before = s.replica.current();
            const model::Id track = before.edit->tracks.at(0)->id;
            model::Id next = before.next_id;
            const model::Id verb = next++;
            const model::Id room = next++;
            CommandReply r;
            EXPECT(apply(s, model::AddBus{verb, "Verb", model::BusMix{}}, r) &&
                       r.result == DispatchResult::Ok,
                   "AddBus was refused: " + r.message);
            EXPECT(apply(s, model::AddBus{room, "Room", model::BusMix{}}, r) &&
                       r.result == DispatchResult::Ok,
                   "a second AddBus was refused: " + r.message);
            model::AddSend send;
            send.strip = track;
            send.send = next++;
            send.slot = 0;
            send.bus = verb;
            send.mix.level_db = -6.0f;
            EXPECT(apply(s, send, r) && r.result == DispatchResult::Ok,
                   "AddSend from a track was refused: " + r.message);
            model::AddSend chain;
            chain.strip = verb;
            chain.send = next++;
            chain.slot = 0;
            chain.bus = room;
            EXPECT(apply(s, chain, r) && r.result == DispatchResult::Ok,
                   "AddSend from a bus was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() { return s.replica.current().revision == before.revision + 4; }),
                   "no update for the sends: " + s.replica_error);
            EXPECT(s.replica.current().edit->buses.size() == before.edit->buses.size() + 2,
                   "the replica does not hold the buses");
            EXPECT(s.replica.current().edit->tracks[0]->sends.size() == 1,
                   "the replica does not hold the track's send");

            const model::Snapshot here = s.replica.current();
            const std::size_t updates = s.inbox.model.size();
            model::AddSend loop;
            loop.strip = room;
            loop.send = next++;
            loop.slot = 0;
            loop.bus = verb;
            EXPECT(apply(s, loop, r) && r.result == DispatchResult::Failed,
                   "a send that closes a loop was accepted");
            EXPECT(mentions(r.message, "feedback loop"), "the refusal does not say it is a loop");
            EXPECT(s.next_publish(rig_), "nothing published after the refusal");
            EXPECT(s.inbox.model.size() == updates, "a refused send sent an update");
            EXPECT(s.replica.current() == here, "a refused send changed the replica");

            model::SendMix pre = *here.mix.find_send(send.send);
            pre.pre = true;
            EXPECT(apply(s, model::SetSendMix{pre}, r) && r.result == DispatchResult::Ok,
                   "SetSendMix was refused: " + r.message);
            ModelRequest undo;
            undo.action = ModelAction::Undo;
            EXPECT(s.await(rig_, s.engine->submit(undo), r) && r.result == DispatchResult::Ok,
                   "undo failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return s.inbox.model.size() == updates + 2; }),
                   "no update for the undo");
            const model::Snapshot after = s.replica.current();
            EXPECT(find_bus_sends(after, verb) == 0, "undo did not take the bus's send away");
            EXPECT(after.mix.find_send(send.send) != nullptr &&
                       after.mix.find_send(send.send)->pre,
                   "undo moved a send's values, which are not an undo step");

            // More buses than the engine was started with room for (its
            // max_buses, 32 by default; the model allows 256): refused
            // whole, with the limit named, and nothing changed.
            model::Compound many;
            model::Id id = after.next_id;
            for (int b = 0; b < 64; ++b) {
                many.ops.push_back(model::AddBus{id++, "Bus", model::BusMix{}});
            }
            ModelRequest add;
            add.action = ModelAction::Apply;
            std::string error;
            EXPECT(model::encode_operation(model::Operation{many}, add.op, error), error);
            const std::size_t seen = s.inbox.model.size();
            EXPECT(s.await(rig_, s.engine->submit(add), r) && r.result == DispatchResult::Failed,
                   "64 more aux buses were accepted");
            EXPECT(mentions(r.message, "(limit: max_buses)"),
                   "the refusal does not name max_buses: " + r.message);
            EXPECT(s.next_publish(rig_), "nothing published after the refusal");
            EXPECT(s.inbox.model.size() == seen, "a refused AddBus sent an update");
            EXPECT(s.replica.current() == after, "a refused AddBus changed the replica");
            return ok();
        }

        static std::size_t find_bus_sends(const model::Snapshot& s, model::Id bus) {
            for (const model::Bus& b : s.edit->buses) {
                if (b.id == bus) return b.sends.size();
            }
            return 0;
        }
    };
    return C(rig, "sends and aux buses").go();
}

// Send and aux fader rides as live parameters (ADR-0022 update of
// 2026-10-31, protocol 34): a ParameterChange with SendLevel or AuxGain,
// naming the send or the bus by model id, is accepted and is no document
// change; an id the document has no send or bus for, a NaN and a value
// past 4 are refused by name, and none of it changes the replica.
int check_live_send_rides(Rig& rig) {
    struct C : Check {
        using Check::Check;

        bool apply(Session& s, const model::Operation& op, CommandReply& r) {
            ModelRequest m;
            m.action = ModelAction::Apply;
            std::string error;
            if (!model::encode_operation(op, m.op, error)) return false;
            return s.await(rig_, s.engine->submit(m), r);
        }

        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }),
                   "no snapshot after connect: " + s.replica_error);
            const model::Snapshot before = s.replica.current();
            model::Id next = before.next_id;
            const model::Id verb = next++;
            CommandReply r;
            EXPECT(apply(s, model::AddBus{verb, "Verb", model::BusMix{}}, r) &&
                       r.result == DispatchResult::Ok,
                   "AddBus was refused: " + r.message);
            model::AddSend send;
            send.strip = before.edit->tracks.at(0)->id;
            send.send = next++;
            send.bus = verb;
            EXPECT(apply(s, send, r) && r.result == DispatchResult::Ok,
                   "AddSend was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() { return s.replica.current().revision == before.revision + 2; }),
                   "no update for the send: " + s.replica_error);

            const model::Snapshot here = s.replica.current();
            const std::size_t updates = s.inbox.model.size();
            ParameterChange p;
            p.param = ParamId::SendLevel;
            p.id = send.send;
            p.value = 0.5f;
            p.gesture = Gesture::Touch;
            EXPECT(s.await(rig_, s.engine->send(p), r) && r.result == DispatchResult::Ok,
                   "a send level ride failed: " + r.message);
            p.gesture = Gesture::Move;
            p.value = 0.25f;
            EXPECT(s.await(rig_, s.engine->send(p), r) && r.result == DispatchResult::Ok,
                   "a send level step failed: " + r.message);
            p.param = ParamId::AuxGain;
            p.id = verb;
            p.value = 2.0f;
            EXPECT(s.await(rig_, s.engine->send(p), r) && r.result == DispatchResult::Ok,
                   "an aux gain ride failed: " + r.message);

            p.id = send.send;
            EXPECT(s.await(rig_, s.engine->send(p), r) && r.result == DispatchResult::Failed &&
                       r.message == "there is no aux bus " + std::to_string(send.send),
                   "an aux gain naming a send was not refused by name: " + r.message);
            p.param = ParamId::SendLevel;
            p.id = verb;
            EXPECT(s.await(rig_, s.engine->send(p), r) && r.result == DispatchResult::Failed &&
                       r.message == "there is no send " + std::to_string(verb),
                   "a send level naming a bus was not refused by name: " + r.message);
            p.id = send.send;
            p.value = std::numeric_limits<float>::quiet_NaN();
            EXPECT(s.await(rig_, s.engine->send(p), r) && r.result == DispatchResult::Failed &&
                       r.message == "send level must be from 0 to 4 (linear)",
                   "a NaN send level was not refused by name: " + r.message);
            p.param = ParamId::AuxGain;
            p.id = verb;
            p.value = 4.5f;
            EXPECT(s.await(rig_, s.engine->send(p), r) && r.result == DispatchResult::Failed &&
                       r.message == "aux gain must be from 0 to 4 (linear)",
                   "an aux gain past 4 was not refused by name: " + r.message);

            EXPECT(s.next_publish(rig_), "nothing published after the rides");
            EXPECT(s.inbox.model.size() == updates, "a ride sent a model update");
            EXPECT(s.replica.current() == here, "a ride changed the replica");
            return ok();
        }
    };
    return C(rig, "live send and aux rides").go();
}

// Output routing (ADR-0024, protocol 30): a strip's output crosses as an
// operation and every replica holds it; an output that would close a loop
// through the buses, or a bus a strip still outputs to being removed, is
// refused, saying so, and changes nothing; undo puts the routing back; a
// bus's solo crosses with its mix.
int check_output_routing(Rig& rig) {
    struct C : Check {
        using Check::Check;

        bool apply(Session& s, const model::Operation& op, CommandReply& r) {
            ModelRequest m;
            m.action = ModelAction::Apply;
            std::string error;
            if (!model::encode_operation(op, m.op, error)) return false;
            return s.await(rig_, s.engine->submit(m), r);
        }

        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }),
                   "no snapshot after connect: " + s.replica_error);
            const model::Snapshot before = s.replica.current();
            const model::Id track = before.edit->tracks.at(0)->id;
            model::Id next = before.next_id;
            const model::Id drums = next++;
            const model::Id verb = next++;
            CommandReply r;
            EXPECT(apply(s, model::AddBus{drums, "Drums", model::BusMix{}}, r) &&
                       r.result == DispatchResult::Ok,
                   "AddBus was refused: " + r.message);
            EXPECT(apply(s, model::AddBus{verb, "Verb", model::BusMix{}}, r) &&
                       r.result == DispatchResult::Ok,
                   "a second AddBus was refused: " + r.message);
            EXPECT(apply(s, model::SetOutput{track, drums}, r) && r.result == DispatchResult::Ok,
                   "SetOutput of a track was refused: " + r.message);
            EXPECT(apply(s, model::SetOutput{drums, verb}, r) && r.result == DispatchResult::Ok,
                   "SetOutput of a bus was refused: " + r.message);
            model::BusMix solo;
            solo.bus = drums;
            solo.solo = true;
            EXPECT(apply(s, model::SetBusMix{solo}, r) && r.result == DispatchResult::Ok,
                   "SetBusMix with a solo was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() { return s.replica.current().revision == before.revision + 5; }),
                   "no update for the routing: " + s.replica_error);
            const model::Snapshot here = s.replica.current();
            EXPECT(here.edit->tracks[0]->output == drums, "the replica does not hold the track's output");
            EXPECT(here.mix.find_bus(drums) != nullptr && here.mix.find_bus(drums)->solo,
                   "the replica does not hold the bus's solo");

            const std::size_t updates = s.inbox.model.size();
            EXPECT(apply(s, model::SetOutput{verb, drums}, r) && r.result == DispatchResult::Failed,
                   "an output that closes a loop was accepted");
            EXPECT(mentions(r.message, "feedback loop"), "the refusal does not say it is a loop");
            EXPECT(s.next_publish(rig_), "nothing published after the refusal");
            EXPECT(apply(s, model::RemoveBus{drums}, r) && r.result == DispatchResult::Failed,
                   "a bus a track outputs to was removed");
            EXPECT(mentions(r.message, "output"), "the refusal does not name the output");
            EXPECT(s.next_publish(rig_), "nothing published after the second refusal");
            EXPECT(s.inbox.model.size() == updates, "a refused operation sent an update");
            EXPECT(s.replica.current() == here, "a refused operation changed the replica");

            // Undo takes the last step, the bus's output; the solo is mix state.
            ModelRequest undo;
            undo.action = ModelAction::Undo;
            EXPECT(s.await(rig_, s.engine->submit(undo), r) && r.result == DispatchResult::Ok,
                   "undo failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return s.inbox.model.size() == updates + 1; }),
                   "no update for the undo");
            const model::Snapshot after = s.replica.current();
            const model::Bus* bus = nullptr;
            for (const model::Bus& b : after.edit->buses) {
                if (b.id == drums) bus = &b;
            }
            EXPECT(bus != nullptr && bus->output == model::kMasterOutput,
                   "undo did not put the bus on the Master");
            EXPECT(after.edit->tracks[0]->output == drums, "undo moved two outputs");
            EXPECT(after.mix.find_bus(drums)->solo, "undo moved a bus's solo, which is not a step");
            return ok();
        }
    };
    return C(rig, "output routing").go();
}

// Side-chain keys (ADR-0058, protocol 69): SetInsertKey crosses as an
// operation; one naming an insert the track does not hold, or a bus the
// session does not have, is refused saying so and changes nothing. Which
// plug-ins take a key is the catalog's, so no engine is asked to key one.
int check_insert_key(Rig& rig) {
    struct C : Check {
        using Check::Check;

        bool apply(Session& s, const model::Operation& op, CommandReply& r) {
            ModelRequest m;
            m.action = ModelAction::Apply;
            std::string error;
            if (!model::encode_operation(op, m.op, error)) return false;
            return s.await(rig_, s.engine->submit(m), r);
        }

        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }),
                   "no snapshot after connect: " + s.replica_error);
            const model::Snapshot before = s.replica.current();
            const model::Id track = before.edit->tracks.at(0)->id;
            const model::Id key = before.next_id;
            CommandReply r;
            EXPECT(apply(s, model::AddBus{key, "Key", model::BusMix{}}, r) &&
                       r.result == DispatchResult::Ok,
                   "AddBus was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() { return s.replica.current().revision == before.revision + 1; }),
                   "no update for the bus: " + s.replica_error);
            const model::Snapshot here = s.replica.current();
            const std::size_t updates = s.inbox.model.size();
            EXPECT(apply(s, model::SetInsertKey{track, key + 1000, key}, r) &&
                       r.result == DispatchResult::Failed,
                   "a key on an insert the track does not hold was accepted");
            EXPECT(mentions(r.message, model::insert_key_refusal::kUnknownInsert),
                   "the refusal does not say the insert is missing");
            EXPECT(s.next_publish(rig_), "nothing published after the refusal");
            EXPECT(apply(s, model::SetInsertKey{track + 1000, key + 1000, key}, r) &&
                       r.result == DispatchResult::Failed,
                   "a key on a track the session does not hold was accepted");
            EXPECT(mentions(r.message, model::insert_key_refusal::kUnknownTrack),
                   "the refusal does not say the track is missing");
            EXPECT(s.next_publish(rig_), "nothing published after the second refusal");
            EXPECT(s.inbox.model.size() == updates, "a refused key sent an update");
            EXPECT(s.replica.current() == here, "a refused key changed the replica");
            return ok();
        }
    };
    return C(rig, "side-chain keys").go();
}

// Automation (ADR-0027, protocol 32): a lane edit crosses as an operation
// and every replica holds it; a point outside its range or a write mode is
// refused, saying so, and changes nothing; undo takes the lane edit back
// and leaves the mode, which is mix state.
int check_automation(Rig& rig) {
    struct C : Check {
        using Check::Check;

        bool apply(Session& s, const model::Operation& op, CommandReply& r) {
            ModelRequest m;
            m.action = ModelAction::Apply;
            std::string error;
            if (!model::encode_operation(op, m.op, error)) return false;
            return s.await(rig_, s.engine->submit(m), r);
        }

        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }),
                   "no snapshot after connect: " + s.replica_error);
            const model::Snapshot before = s.replica.current();
            const model::Id track = before.edit->tracks.at(0)->id;
            const model::AutomationParam vol = model::AutomationParam::Volume;
            CommandReply r;
            EXPECT(apply(s, model::EditAutomation{track, vol, 0, model::kMaxInteger,
                                                  {{0, -6.0f}, {48000, 0.0f}}},
                         r) &&
                       r.result == DispatchResult::Ok,
                   "EditAutomation was refused: " + r.message);
            EXPECT(apply(s, model::EditAutomation{track, vol, 24000, 30000, {{24000, -3.0f}}}, r) &&
                       r.result == DispatchResult::Ok,
                   "a range EditAutomation was refused: " + r.message);
            model::TrackMix mix = *before.mix.find(track);
            mix.automation = model::AutomationMode::Off;
            EXPECT(apply(s, model::SetMix{mix}, r) && r.result == DispatchResult::Ok,
                   "SetMix with automation off was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() { return s.replica.current().revision == before.revision + 3; }),
                   "no update for the automation: " + s.replica_error);
            const model::Snapshot here = s.replica.current();
            const model::AutomationLane* lane = here.edit->tracks[0]->lane(vol);
            EXPECT(lane != nullptr && lane->points.size() == 3,
                   "the replica does not hold the lane's three points");
            EXPECT(here.mix.find(track)->automation == model::AutomationMode::Off,
                   "the replica does not hold the automation mode");

            const std::size_t updates = s.inbox.model.size();
            EXPECT(apply(s, model::EditAutomation{track, vol, 100, 200, {{300, 0.0f}}}, r) &&
                       r.result == DispatchResult::Failed,
                   "a point outside its range was accepted");
            EXPECT(mentions(r.message, "outside the range"), "the refusal does not name the range");
            EXPECT(s.next_publish(rig_), "nothing published after the refusal");
            // Protocol 124 (ADR-0373): volume trim is folded into Volume.
            EXPECT(apply(s,
                         model::EditAutomation{track, model::AutomationParam::VolumeTrim, 0,
                                               model::kMaxInteger, {{0, 3.0f}}},
                         r) &&
                       r.result == DispatchResult::Failed,
                   "a volume trim lane was accepted");
            EXPECT(mentions(r.message, "ADR-0373"), "the refusal does not say why");
            EXPECT(s.next_publish(rig_), "nothing published after the second refusal");
            EXPECT(s.inbox.model.size() == updates, "a refused operation sent an update");
            EXPECT(s.replica.current() == here, "a refused operation changed the replica");

            ModelRequest undo;
            undo.action = ModelAction::Undo;
            EXPECT(s.await(rig_, s.engine->submit(undo), r) && r.result == DispatchResult::Ok,
                   "undo failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return s.inbox.model.size() == updates + 1; }),
                   "no update for the undo");
            const model::Snapshot after = s.replica.current();
            lane = after.edit->tracks[0]->lane(vol);
            EXPECT(lane != nullptr && lane->points.size() == 2, "undo did not take the range edit back");
            EXPECT(after.mix.find(track)->automation == model::AutomationMode::Off,
                   "undo moved the automation mode, which is not a step");
            return ok();
        }
    };
    return C(rig, "automation").go();
}

// Duplicate Tracks' Automation checkbox (ADR-0023, update of 2026-10-31):
// off, the copy arrives with no lanes and still with its source's mode,
// which is mix state; on, it arrives with its source's lanes.
int check_duplicate_automation(Rig& rig) {
    struct C : Check {
        using Check::Check;

        bool apply(Session& s, const model::Operation& op, CommandReply& r) {
            ModelRequest m;
            m.action = ModelAction::Apply;
            std::string error;
            if (!model::encode_operation(op, m.op, error)) return false;
            return s.await(rig_, s.engine->submit(m), r);
        }
        static const model::TrackEdit* track_of(const model::Snapshot& s, model::Id id) {
            for (const auto& t : s.edit->tracks) {
                if (t->id == id) return t.get();
            }
            return nullptr;
        }

        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }),
                   "no snapshot after connect: " + s.replica_error);
            const model::Snapshot before = s.replica.current();
            const std::size_t n = before.edit->tracks.size();
            EXPECT(n >= 2, "the check needs two tracks");
            const model::Id source = before.edit->tracks.at(0)->id;
            const model::AutomationParam vol = model::AutomationParam::Volume;
            CommandReply r;
            // Every engine track is in use; the copy needs one free.
            EXPECT(apply(s, model::RemoveTrack{model::track_order(*before.edit).back()}, r) &&
                       r.result == DispatchResult::Ok,
                   "deleting the last track failed: " + r.message);
            EXPECT(apply(s, model::EditAutomation{source, vol, 0, model::kMaxInteger,
                                                  {{0, -6.0f}, {48000, 0.0f}}},
                         r) &&
                       r.result == DispatchResult::Ok,
                   "EditAutomation was refused: " + r.message);
            // Off is not the default mode, so a copy that took the default
            // instead of its source's would show.
            model::TrackMix mix = *before.mix.find(source);
            mix.automation = model::AutomationMode::Off;
            EXPECT(apply(s, model::SetMix{mix}, r) && r.result == DispatchResult::Ok,
                   "SetMix with automation off was refused: " + r.message);

            model::DuplicateTrack dup;
            dup.source = source;
            EXPECT(s.until(rig_, [&]() { return s.replica.current().revision == before.revision + 3; }),
                   "no update for the setup: " + s.replica_error);
            dup.track = s.replica.current().next_id;
            dup.name = model::duplicate_track_name(s.replica.current(), source);
            dup.automation = false;
            EXPECT(apply(s, dup, r) && r.result == DispatchResult::Ok,
                   "the duplicate without automation failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return s.replica.current().edit->tracks.size() == n; }),
                   "no duplicate: " + s.replica_error);
            model::Snapshot here = s.replica.current();
            const model::TrackEdit* copy = track_of(here, dup.track);
            EXPECT(copy != nullptr, "the replica has no track with the duplicate's id");
            EXPECT(copy->automation.empty(), "the duplicate without automation has lanes");
            EXPECT(here.mix.find(dup.track) != nullptr &&
                       here.mix.find(dup.track)->automation == model::AutomationMode::Off,
                   "the duplicate does not have its source's automation mode");
            const model::TrackEdit* kept = track_of(here, source);
            EXPECT(kept != nullptr && kept->lane(vol) != nullptr && kept->lane(vol)->points.size() == 2,
                   "duplicating without automation changed the source's lane");

            ModelRequest undo;
            undo.action = ModelAction::Undo;
            EXPECT(s.await(rig_, s.engine->submit(undo), r) && r.result == DispatchResult::Ok,
                   "undoing the duplicate failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return s.replica.current().edit->tracks.size() == n - 1; }),
                   "the undo left the duplicate");
            dup.track = s.replica.current().next_id;
            dup.automation = true;
            EXPECT(apply(s, dup, r) && r.result == DispatchResult::Ok,
                   "the duplicate with automation failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return s.replica.current().edit->tracks.size() == n; }),
                   "no second duplicate: " + s.replica_error);
            here = s.replica.current();
            copy = track_of(here, dup.track);
            EXPECT(copy != nullptr && copy->lane(vol) != nullptr &&
                       *copy->lane(vol) == *track_of(here, source)->lane(vol),
                   "the duplicate with automation does not hold its source's lane");
            EXPECT(here.mix.find(dup.track)->automation == model::AutomationMode::Off,
                   "the duplicate with automation does not have its source's mode");
            return ok();
        }
    };
    return C(rig, "duplicate automation").go();
}

// Track structure (ADR-0023): no track past the engine's count; outside a
// take the record arm goes with its track when the tracks move; during a
// take nothing may delete or move the armed track, by an operation, an
// undo or a redo, while what leaves it in place is accepted.
int check_track_structure(Rig& rig) {
    struct C : Check {
        using Check::Check;

        uint64_t apply(Session& s, const model::Operation& op) {
            ModelRequest m;
            m.action = ModelAction::Apply;
            std::string error;
            if (!model::encode_operation(op, m.op, error)) return 0;
            return s.engine->submit(m);
        }
        uint64_t step(Session& s, ModelAction a) {
            ModelRequest m;
            m.action = a;
            return s.engine->submit(m);
        }
        std::vector<model::Id> order(Session& s) {
            return model::track_order(*s.replica.current().edit);
        }

        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }),
                   "no snapshot after connect: " + s.replica_error);
            StateView& v = s.engine->state();
            const uint32_t n = document_tracks(s.engine->hello());
            EXPECT(n >= 3, "the suite needs three tracks");
            EXPECT(s.replica.current().edit->tracks.size() == n, "not one track per input");
            CommandReply r;

            model::AddTrack add;
            add.track = s.replica.current().next_id;
            add.playlist = add.track + 1;
            add.name = "One more";
            add.playlist_name = "One more.01";
            add.mix.input = {0};
            EXPECT(s.await(rig_, apply(s, add), r), "no reply");
            if (n < s.engine->hello().track_count) {
                // Room in the engine's capacity (ADR-0271): accepted, and
                // undone, so the rest starts from the inputs' tracks.
                EXPECT(r.result == DispatchResult::Ok, "a track within the capacity was refused: " +
                                                           r.message);
                EXPECT(s.await(rig_, step(s, ModelAction::Undo), r) &&
                           r.result == DispatchResult::Ok,
                       "undoing the added track failed: " + r.message);
                EXPECT(s.until(rig_, [&]() { return order(s).size() == n; }),
                       "the added track was not undone");
            } else {
                EXPECT(r.result == DispatchResult::Failed &&
                           mentions(r.message, "delete a track before adding another"),
                       "a track past the engine's count was accepted");
            }

            const std::vector<model::Id> start = order(s);
            const model::Id t0 = start[0], t1 = start[1];
            const std::string name0 = s.replica.current().edit->tracks[0]->name;
            EXPECT(s.await(rig_, apply(s, model::RemoveTrack{start.back()}), r) &&
                       r.result == DispatchResult::Ok,
                   "deleting the last track failed: " + r.message);
            // An engine whose new plan is not yet playing refuses arming
            // for a moment, by name (ADR-0023 §4): asked again until done.
            EXPECT(s.until(rig_,
                           [&]() {
                               return s.await(rig_, s.command("track.toggle_arm", 0), r) &&
                                      r.result == DispatchResult::Ok;
                           }),
                   "arming track 1 failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return v.track(0).armed(); }), "track 1 never armed");

            // Swapped: the arm moves to row 2 with its track.
            std::vector<model::Id> swapped = order(s);
            std::swap(swapped[0], swapped[1]);
            EXPECT(s.await(rig_, apply(s, model::ReorderTracks{swapped}), r) &&
                       r.result == DispatchResult::Ok,
                   "the reorder failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return v.track(1).armed() && !v.track(0).armed(); }),
                   "the arm did not follow its track to row 2");

            // A duplicate lands below its source, disarmed.
            model::DuplicateTrack dup;
            dup.source = t0;
            dup.track = s.replica.current().next_id;
            dup.name = model::duplicate_track_name(s.replica.current(), t0);
            EXPECT(s.await(rig_, apply(s, dup), r) && r.result == DispatchResult::Ok,
                   "the duplicate failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return order(s).size() == n; }), "no duplicate");
            EXPECT(order(s)[2] == dup.track, "the duplicate is not below its source");
            EXPECT(s.next_publish(rig_), "nothing published after the duplicate");
            EXPECT(v.track(1).armed() && !v.track(2).armed(),
                   "the duplicate took the arm, or the source lost it");
            EXPECT(s.await(rig_, step(s, ModelAction::Undo), r) && r.result == DispatchResult::Ok,
                   "undoing the duplicate failed: " + r.message);

            EXPECT(s.await(rig_, s.command("transport.record"), r) &&
                       r.result == DispatchResult::Ok,
                   "record failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return v.transport().state == TransportState::Recording; }),
                   "no take");
            EXPECT(s.await(rig_, apply(s, model::RemoveTrack{t0}), r), "no reply");
            EXPECT(r.result == DispatchResult::Failed &&
                       mentions(r.message, ("\"" + name0 + "\" is recording").c_str()) &&
                       mentions(r.message, "before deleting it"),
                   "the recording track was deleted during its take");
            EXPECT(s.await(rig_, apply(s, model::RemoveTrack{t1}), r), "no reply");
            EXPECT(r.result == DispatchResult::Failed && mentions(r.message, "before moving it"),
                   "a delete above the recording track moved it during its take");
            // Below it, nothing moves: the redo and a delete are accepted.
            EXPECT(s.await(rig_, step(s, ModelAction::Redo), r) && r.result == DispatchResult::Ok,
                   "a redo below the recording track was refused: " + r.message);
            EXPECT(s.await(rig_, apply(s, model::RemoveTrack{dup.track}), r) &&
                       r.result == DispatchResult::Ok,
                   "a delete below the recording track was refused: " + r.message);
            EXPECT(s.await(rig_, step(s, ModelAction::Undo), r) && r.result == DispatchResult::Ok,
                   "undoing that delete failed: " + r.message);
            EXPECT(s.await(rig_, step(s, ModelAction::Undo), r) && r.result == DispatchResult::Ok,
                   "undoing the duplicate again failed: " + r.message);
            // The reorder would put it back on row 1.
            EXPECT(s.await(rig_, step(s, ModelAction::Undo), r), "no reply");
            EXPECT(r.result == DispatchResult::Failed && mentions(r.message, "before moving it"),
                   "an undo moved the recording track during its take");
            EXPECT(order(s)[1] == t0, "a refusal changed the order");

            EXPECT(s.await(rig_, s.command("transport.stop"), r) && r.result == DispatchResult::Ok,
                   "stop failed: " + r.message);
            // Once the take has closed, undo reaches the reorder (an engine
            // that places its takes undoes that step first) and the arm
            // goes back to row 1 with its track.
            EXPECT(s.until(rig_,
                           [&]() {
                               if (order(s)[0] == t0) return true;
                               CommandReply u;
                               s.await(rig_, step(s, ModelAction::Undo), u);
                               return order(s)[0] == t0;
                           }),
                   "the reorder could not be undone after the take");
            EXPECT(s.until(rig_, [&]() { return v.track(0).armed() && !v.track(1).armed(); }),
                   "the arm did not follow its track back to row 1");
            return ok();
        }
    };
    return C(rig, "track structure").go();
}

uint64_t submit_op(Session& s, const model::Operation& op) {
    ModelRequest m;
    m.action = ModelAction::Apply;
    std::string error;
    if (!model::encode_operation(op, m.op, error)) return 0;
    return s.engine->submit(m);
}

// Track 1 armed, asked again while an engine says tracks are moving.
bool arm_first_track(Rig& rig, Session& s) {
    CommandReply r;
    return s.until(rig, [&]() {
        return s.await(rig, s.command("track.toggle_arm", 0), r) && r.result == DispatchResult::Ok;
    }) && s.until(rig, [&]() { return s.engine->state().track(0).armed(); });
}

// #162 review B2: a take punched out while rolling closes on the disk
// thread, and is placed on the tracks at their rows once its files are
// in. Until then nothing moves or goes, armed or not, disarmed or not.
int check_track_structure_while_closing(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }),
                   "no snapshot after connect: " + s.replica_error);
            StateView& v = s.engine->state();
            const std::vector<model::Id> rows = model::track_order(*s.replica.current().edit);
            CommandReply r;
            // A second playlist for track 1, which the closing take must
            // not be moved onto (ADR-0026 §4).
            const model::Id alt = s.replica.current().next_id;
            EXPECT(s.await(rig_, submit_op(s, model::AddPlaylist{rows[0], alt, "Closing alt"}), r) &&
                       r.result == DispatchResult::Ok,
                   "adding a playlist failed: " + r.message);
            EXPECT(arm_first_track(rig_, s), "track 1 could not be armed");
            EXPECT(s.await(rig_, s.command("transport.record"), r) && r.result == DispatchResult::Ok,
                   "record failed: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       return v.transport().state == TransportState::Recording &&
                              v.transport().playhead > 0;
                   }),
                   "no take");
            const int32_t take = v.transport().take;
            if (!rig_.hold_takes_closing(*s.engine, true)) {
                s.command("transport.stop");
                return skip("this rig cannot hold a take closing");
            }
            EXPECT(s.await(rig_, s.command("transport.punch"), r) && r.result == DispatchResult::Ok,
                   "the punch-out failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return v.transport().state == TransportState::Rolling; }),
                   "the punch-out did not leave the transport rolling");
            EXPECT(s.await(rig_, s.command("track.disarm_all"), r) && r.result == DispatchResult::Ok,
                   "disarm all failed: " + r.message);
            const std::string closing = "take " + std::to_string(take) + " is still closing";
            EXPECT(s.await(rig_, submit_op(s, model::RemoveTrack{rows[0]}), r), "no reply");
            EXPECT(r.result == DispatchResult::Failed && mentions(r.message, closing.c_str()),
                   "the punched take's track was deleted while it closed");
            EXPECT(s.await(rig_, submit_op(s, model::RemoveTrack{rows.back()}), r), "no reply");
            EXPECT(r.result == DispatchResult::Failed && mentions(r.message, closing.c_str()),
                   "a track was deleted while a take closed");
            std::vector<model::Id> swapped = rows;
            std::swap(swapped[0], swapped[1]);
            EXPECT(s.await(rig_, submit_op(s, model::ReorderTracks{swapped}), r), "no reply");
            EXPECT(r.result == DispatchResult::Failed && mentions(r.message, closing.c_str()),
                   "tracks were reordered while a take closed");
            EXPECT(model::track_order(*s.replica.current().edit) == rows, "a refusal moved a track");
            EXPECT(s.await(rig_, submit_op(s, model::SetActivePlaylist{rows[0], alt}), r), "no reply");
            EXPECT(r.result == DispatchResult::Failed && mentions(r.message, closing.c_str()) &&
                       mentions(r.message, "choose another playlist"),
                   "the punched take's track chose another playlist while it closed");

            EXPECT(rig_.hold_takes_closing(*s.engine, false), "the rig cannot let the take close");
            EXPECT(s.until(rig_,
                           [&]() {
                               CommandReply d;
                               return s.await(rig_, submit_op(s, model::RemoveTrack{rows.back()}), d) &&
                                      d.result == DispatchResult::Ok;
                           }),
                   "a track could not be deleted once the take was in");
            EXPECT(s.await(rig_, s.command("transport.stop"), r) && r.result == DispatchResult::Ok,
                   "stop failed: " + r.message);
            return ok();
        }
    };
    return C(rig, "track structure while a take closes").go();
}

// The same while a take is about to start: it has its rows already.
int check_track_structure_while_starting(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }),
                   "no snapshot after connect: " + s.replica_error);
            StateView& v = s.engine->state();
            const std::vector<model::Id> rows = model::track_order(*s.replica.current().edit);
            CommandReply r;
            const model::Id alt = s.replica.current().next_id;
            EXPECT(s.await(rig_, submit_op(s, model::AddPlaylist{rows.back(), alt, "Starting alt"}), r) &&
                       r.result == DispatchResult::Ok,
                   "adding a playlist failed: " + r.message);
            EXPECT(arm_first_track(rig_, s), "track 1 could not be armed");
            if (!rig_.hold_record_start(*s.engine, true)) return skip("this rig cannot hold a take back");
            // Answered when the take starts or is withdrawn, not awaited.
            s.command("transport.record");
            EXPECT(s.await(rig_, submit_op(s, model::RemoveTrack{rows.back()}), r), "no reply");
            EXPECT(r.result == DispatchResult::Failed && mentions(r.message, "about to start"),
                   "a track was deleted while a take was about to start");
            EXPECT(s.await(rig_, submit_op(s, model::SetActivePlaylist{rows.back(), alt}), r),
                   "no reply");
            EXPECT(r.result == DispatchResult::Failed && mentions(r.message, "about to start") &&
                       mentions(r.message, "choose another playlist"),
                   "a track chose another playlist while a take was about to start");
            EXPECT(s.next_publish(rig_), "nothing published after the refusal");
            EXPECT(v.transport().state != TransportState::Recording, "the held take started");
            EXPECT(s.await(rig_, s.command("transport.stop"), r) && r.result == DispatchResult::Ok,
                   "stop failed: " + r.message);
            EXPECT(rig_.hold_record_start(*s.engine, false), "the rig cannot release the take");
            EXPECT(s.until(rig_,
                           [&]() {
                               CommandReply d;
                               return s.await(rig_, submit_op(s, model::RemoveTrack{rows.back()}), d) &&
                                      d.result == DispatchResult::Ok;
                           }),
                   "a track could not be deleted once the take was withdrawn");
            EXPECT(v.transport().state != TransportState::Recording, "the withdrawn take started");
            return ok();
        }
    };
    return C(rig, "track structure while a take starts").go();
}

// Playlists during a take (ADR-0026 §4): the armed track keeps the
// playlist it records onto, by an operation, a compound, an undo or a
// redo; a track that is not recording may choose another. The closed take
// lands on the playlist that was active when Record was pressed.
int check_playlists_during_take(Rig& rig) {
    struct C : Check {
        using Check::Check;
        model::Id active(Session& s, model::Id track) {
            for (const auto& t : s.replica.current().edit->tracks)
                if (t->id == track) return t->active_playlist;
            return 0;
        }
        std::size_t regions(Session& s, model::Id playlist) {
            for (const auto& t : s.replica.current().edit->tracks)
                for (const auto& p : t->playlists)
                    if (p->id == playlist) return p->regions.size();
            return 0;
        }
        uint64_t step(Session& s, ModelAction a) {
            ModelRequest m;
            m.action = a;
            return s.engine->submit(m);
        }
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }),
                   "no snapshot after connect: " + s.replica_error);
            StateView& v = s.engine->state();
            const std::vector<model::Id> rows = model::track_order(*s.replica.current().edit);
            EXPECT(rows.size() >= 2, "the suite needs two tracks");
            const model::Id t0 = rows[0], t1 = rows[1];
            const model::Id first = active(s, t0);
            const model::Id alt0 = s.replica.current().next_id, alt1 = alt0 + 1;
            CommandReply r;
            EXPECT(s.await(rig_,
                           submit_op(s, model::Compound{{model::AddPlaylist{t0, alt0, "Take alt A"},
                                                         model::AddPlaylist{t1, alt1, "Take alt B"}},
                                                        "New Playlists"}),
                           r) &&
                       r.result == DispatchResult::Ok,
                   "adding playlists failed: " + r.message);
            // Two steps: undoing the second would choose alt0 on track 1.
            EXPECT(s.await(rig_, submit_op(s, model::SetActivePlaylist{t0, alt0}), r) &&
                       r.result == DispatchResult::Ok,
                   "choosing a playlist failed: " + r.message);
            EXPECT(s.await(rig_, submit_op(s, model::SetActivePlaylist{t0, first}), r) &&
                       r.result == DispatchResult::Ok,
                   "choosing the first playlist again failed: " + r.message);
            const std::size_t before = regions(s, first);
            EXPECT(arm_first_track(rig_, s), "track 1 could not be armed");
            EXPECT(s.await(rig_, s.command("transport.record"), r) && r.result == DispatchResult::Ok,
                   "record failed: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       return v.transport().state == TransportState::Recording &&
                              v.transport().playhead > 0;
                   }),
                   "no take");

            EXPECT(s.await(rig_, submit_op(s, model::SetActivePlaylist{t0, alt0}), r), "no reply");
            EXPECT(r.result == DispatchResult::Failed && mentions(r.message, "is recording") &&
                       mentions(r.message, "before choosing another playlist"),
                   "the recording track chose another playlist during its take");
            EXPECT(s.await(rig_,
                           submit_op(s, model::Compound{{model::SetActivePlaylist{t1, alt1},
                                                         model::SetActivePlaylist{t0, alt0}},
                                                        "Both"}),
                           r),
                   "no reply");
            EXPECT(r.result == DispatchResult::Failed && mentions(r.message, "is recording"),
                   "a compound chose another playlist for the recording track");
            EXPECT(active(s, t1) != alt1, "a refused compound's first member stayed");
            EXPECT(s.await(rig_, step(s, ModelAction::Undo), r), "no reply");
            EXPECT(r.result == DispatchResult::Failed && mentions(r.message, "is recording"),
                   "an undo chose another playlist for the recording track");
            EXPECT(s.await(rig_, submit_op(s, model::SetActivePlaylist{t1, alt1}), r) &&
                       r.result == DispatchResult::Ok,
                   "a track that is not recording could not choose a playlist: " + r.message);
            EXPECT(s.await(rig_, step(s, ModelAction::Undo), r) && r.result == DispatchResult::Ok,
                   "undoing the other track's choice failed: " + r.message);
            EXPECT(s.await(rig_, step(s, ModelAction::Redo), r) && r.result == DispatchResult::Ok,
                   "redoing the other track's choice failed: " + r.message);
            EXPECT(active(s, t0) == first, "a refusal changed the recording track's playlist");

            EXPECT(s.await(rig_, s.command("transport.stop"), r) && r.result == DispatchResult::Ok,
                   "stop failed: " + r.message);
            // Accepted once the take is in: it closed before the switch.
            EXPECT(s.until(rig_,
                           [&]() {
                               CommandReply d;
                               return s.await(rig_, submit_op(s, model::SetActivePlaylist{t0, alt0}),
                                              d) &&
                                      d.result == DispatchResult::Ok;
                           }),
                   "the playlist could not be chosen once the take was in");
            EXPECT(regions(s, alt0) == 0, "the take landed on another playlist");
            if (rig_.places_closed_takes()) {
                EXPECT(regions(s, first) > before,
                       "the take did not land on the playlist active at Record");
            }
            return ok();
        }
    };
    return C(rig, "playlists during a take").go();
}

int check_model(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            // The replica starts from the whole document, unasked.
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }),
                   "no snapshot after connect: " + s.replica_error);
            EXPECT(s.replica.current().edit->tracks.size() == document_tracks(s.engine->hello()),
                   "the document's tracks are not one per input");
            const uint64_t rev0 = s.replica.current().revision;

            model::AddMarker add;
            add.marker.id = s.replica.current().next_id;
            add.marker.position = 48000;
            add.marker.name = "Verse";
            std::string bytes, error;
            EXPECT(model::encode_operation(add, bytes, error), error);
            ModelRequest m;
            m.action = ModelAction::Apply;
            m.op = bytes;
            CommandReply r;
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                   "a valid operation was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() { return s.replica.current().revision == rev0 + 1; }),
                   "no update for the operation: " + s.replica_error);
            EXPECT(s.replica.current().edit->markers->markers.size() == 1, "no marker");
            const ModelUpdate& op = s.inbox.model.back();
            EXPECT(op.kind == ModelUpdateKind::Op && op.undo_floor <= op.revision,
                   "the update is not an Op with its floor");

            m.action = ModelAction::Undo;
            m.op.clear();
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                   "undo failed");
            EXPECT(s.until(rig_, [&]() { return s.replica.current().revision == rev0 + 2; }),
                   "no update for the undo");
            EXPECT(s.inbox.model.back().kind == ModelUpdateKind::Undo, "not an Undo");
            EXPECT(s.replica.current().edit->markers->markers.empty(), "undo left the marker");
            m.action = ModelAction::Redo;
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                   "redo failed");
            EXPECT(s.until(rig_, [&]() { return s.replica.current().revision == rev0 + 3; }),
                   "no update for the redo");
            EXPECT(s.replica.current().edit->markers->markers.size() == 1, "redo lost it");

            // Refusals change nothing and send no update.
            const std::size_t updates = s.inbox.model.size();
            m.action = ModelAction::Apply;
            m.op = "{";
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Failed,
                   "bytes that are not an operation were accepted");
            EXPECT(mentions(r.message, "operation"), "the refusal does not say why");
            model::RemoveMarker gone;
            gone.marker = 999999;
            EXPECT(model::encode_operation(gone, m.op, error), error);
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Failed,
                   "an operation on nothing was accepted");
            EXPECT(!r.message.empty(), "the refusal does not say why");
            m.action = ModelAction::Redo;
            m.op.clear();
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Failed,
                   "a redo with nothing to redo was accepted");
            EXPECT(s.inbox.model.size() == updates, "a refusal sent an update");

            m.action = ModelAction::Resync;
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                   "resync failed");
            EXPECT(s.until(rig_, [&]() { return s.inbox.model.size() == updates + 1; }),
                   "no snapshot for the resync");
            EXPECT(s.inbox.model.back().kind == ModelUpdateKind::Snapshot, "not a Snapshot");
            EXPECT(s.replica.synced() && s.replica.current().revision == rev0 + 3,
                   "the resync moved the revision");

            // The snapshot carries the undo window: undo and redo after it
            // go on applying with no further snapshot.
            EXPECT(s.replica.can_undo(), "the resynced replica has no undo");
            const ModelAction moves[] = {ModelAction::Undo, ModelAction::Redo, ModelAction::Undo};
            uint64_t rev = rev0 + 3;
            for (const ModelAction a : moves) {
                m.action = a;
                EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                       "undo or redo after the resync failed: " + r.message);
                ++rev;
                EXPECT(s.until(rig_, [&]() { return s.replica.current().revision == rev; }),
                       "the replica lost track after the resync: " + s.replica_error);
            }
            EXPECT(s.replica_error.empty(), "the replica refused an update: " + s.replica_error);
            EXPECT(s.replica.synced() && s.replica.current().edit->markers->markers.empty(),
                   "undo after the resync did not remove the marker");
            EXPECT(s.inbox.model.size() == updates + 4, "a further snapshot was needed");
            return ok();
        }
    };
    return C(rig, "model operations, undo, redo, resync").go();
}

// File > Open on the engine's document: a session file's bytes replace it,
// every replica is sent the Snapshot, and undo does not reach back into the
// session before. A file that does not load, or one at another rate, is
// refused with a reason and changes nothing.
int check_load(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }), "no snapshot");
            model::AddMarker add;
            add.marker.id = s.replica.current().next_id;
            add.marker.position = 1000;
            add.marker.name = "Before";
            ModelRequest m;
            std::string error;
            EXPECT(model::encode_operation(add, m.op, error), error);
            CommandReply r;
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                   "the marker was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() { return s.replica.can_undo(); }), "no undo step");

            // Another session: the engine's own, renamed, marker and all.
            model::Snapshot other = s.replica.current();
            other.settings.name = "Opened";
            std::string bytes;
            model::WriteInfo info;
            info.written_by = "conformance";
            EXPECT(model::serialize(other, info, bytes, error), error);
            const std::size_t updates = s.inbox.model.size();
            m.action = ModelAction::Load;
            m.op = wire::encode_load("", bytes);
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                   "a valid session was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() { return s.inbox.model.size() > updates; }),
                   "no snapshot after the load");
            EXPECT(s.inbox.model.back().kind == ModelUpdateKind::Snapshot, "not a Snapshot");
            EXPECT(s.replica.synced() && s.replica.current().settings.name == "Opened",
                   "the replica is not the opened session: " + s.replica_error);
            EXPECT(s.replica.current().edit->markers->markers.size() == 1,
                   "the opened session lost its marker");
            EXPECT(!s.replica.can_undo(), "undo reaches into the session before");

            // Refusals.
            const std::size_t after = s.inbox.model.size();
            m.op = wire::encode_load("", "{\"not\": \"a session\"}");
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Failed,
                   "bytes that are not a session were loaded");
            EXPECT(mentions(r.message, "session"), "the refusal does not say why");
            other.settings.sample_rate = s.engine->hello().sample_rate == 44100 ? 48000 : 44100;
            EXPECT(model::serialize(other, info, m.op, error), error);
            m.op = wire::encode_load("", m.op);
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Failed,
                   "a session at another rate was loaded");
            EXPECT(mentions(r.message, "Hz"), "the refusal does not name the rates");
            EXPECT(s.inbox.model.size() == after, "a refusal sent an update");
            EXPECT(s.replica.current().settings.name == "Opened", "a refusal changed the document");
            return ok();
        }
    };
    return C(rig, "load another session").go();
}

// ADR-0015 §4, protocol 10: a session with MIDI opened as a Load in parts,
// its sequences' chunks ahead in LoadPart requests, a sequence across
// several parts where it does not fit one, and sent back to every
// replica as a Snapshot in parts: header, the chunk table's parts, the
// window, with nothing in between. A part that does not decode abandons the
// Load, which is then refused with its reason and changes nothing.
int check_load_in_parts(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }), "no snapshot");
            model::History h(s.replica.current());
            model::AddTrack t;
            t.track = h.current().next_id;
            t.playlist = t.track + 1;
            t.name = "Keys";
            t.playlist_name = "Keys.01";
            t.kind = model::TrackKind::Midi;
            t.channels = 0;
            std::string error;
            EXPECT(h.apply(t, error), error);
            for (int k = 0; k < 3; ++k) {
                model::MidiLists l;
                for (int i = 0; i < 400; ++i) {
                    l.events.push_back(model::MidiEvent{i * 24000, 0xB0, 1,
                                                        static_cast<uint8_t>((i + k) & 0x7F)});
                }
                model::MidiRegion r;
                r.id = h.current().next_id;
                r.name = "Keys_0" + std::to_string(k);
                r.position = k * 40 * model::kTicksPerQuarter;
                r.length = 20 * model::kTicksPerQuarter;
                r.data = std::make_shared<const model::MidiSequence>(l);
                EXPECT(h.apply(model::PlaceMidiRegion{t.playlist, r, 0, {}}, error), error);
            }
            model::Snapshot other = h.current();
            other.settings.name = "Opened in parts";
            model::WriteInfo info;
            info.written_by = "conformance";
            std::string session;
            std::vector<std::string> parts;
            EXPECT(model::encode_load_parts(other, info, session, parts, error, nullptr, 1500),
                   error);
            EXPECT(parts.size() > 3, "expected the sequences split across parts");

            const std::size_t updates = s.inbox.model.size();
            ModelRequest m;
            CommandReply r;
            for (const std::string& p : parts) {
                m.action = ModelAction::LoadPart;
                m.op = p;
                EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                       "a part was refused: " + r.message);
            }
            EXPECT(s.inbox.model.size() == updates, "a part sent an update");
            m.action = ModelAction::Load;
            m.op = wire::encode_load("", session);
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                   "the session was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       return s.replica.synced() &&
                              s.replica.current().settings.name == "Opened in parts";
                   }),
                   "the replica is not the opened session: " + s.replica_error);
            EXPECT(s.inbox.model.size() >= updates + 3 &&
                       s.inbox.model[updates].kind == ModelUpdateKind::SnapshotHeader,
                   "the Snapshot did not begin with its header");
            const ModelUpdate& head = s.inbox.model[updates];
            EXPECT(s.inbox.model.size() == updates + head.part_count + 2,
                   "something came between the header and the window");
            for (uint64_t i = 1; i <= head.part_count; ++i) {
                EXPECT(s.inbox.model[updates + i].kind == ModelUpdateKind::SnapshotPart &&
                           s.inbox.model[updates + i].bytes.size() <= wire::kMaxPartBytes,
                       "not a part");
            }
            EXPECT(s.inbox.model.back().kind == ModelUpdateKind::Snapshot, "no window last");
            const auto& regions =
                s.replica.current().edit->tracks.back()->midi_playlists[0]->regions;
            EXPECT(regions.size() == 3 && !regions[1].data->missing &&
                       regions[1].data->events().size() == 400 &&
                       regions[1].data->events()[5].data2 == 6,
                   "the opened session's MIDI did not arrive");

            // A part that does not decode: refused, and the Load after it too.
            const std::size_t after = s.inbox.model.size();
            m.action = ModelAction::LoadPart;
            m.op = parts[0].substr(0, parts[0].size() - 1);
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Failed,
                   "a part cut short was accepted");
            other.settings.name = "Never opened";
            EXPECT(model::encode_load_parts(other, info, session, parts, error, nullptr, 1500),
                   error);
            m.action = ModelAction::Load;
            m.op = wire::encode_load("", session);
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Failed,
                   "a Load after a refused part was opened");
            EXPECT(mentions(r.message, "a part of the session was refused"),
                   "the refusal does not name the part: " + r.message);
            EXPECT(s.inbox.model.size() == after, "a refusal sent an update");
            EXPECT(s.replica.current().settings.name == "Opened in parts",
                   "a refusal changed the document");
            return ok();
        }
    };
    return C(rig, "load in parts, snapshot in parts").go();
}

// A take that stops writing is said at once, with the take and the reason,
// and on the state block; stopping it reports the take as failed; the next
// take that records cleanly clears both.
// Inserts (ADR-0012 §8). Every engine sends a catalog after the Snapshot.
// One that offers a usable plugin with the first track's channel count is
// held to the whole path: the insert in the document and the state block,
// its parameters checked against the catalog, its bypass shown, undo
// taking it out. One that offers none (an engine built before
// engine/plugin_client) must refuse an insert by saying why, as
// NotImplemented or Failed, and change nothing.
int check_inserts(Rig& rig) {
    struct C : Check {
        using Check::Check;

        bool apply(Session& s, const model::Operation& op, CommandReply& r) {
            ModelRequest m;
            m.action = ModelAction::Apply;
            std::string error;
            if (!model::encode_operation(op, m.op, error)) return false;
            return s.await(rig_, s.engine->submit(m), r);
        }

        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced() && !s.inbox.catalogs.empty(); }),
                   "no plugin catalog after the snapshot");
            const PluginCatalog catalog = s.inbox.catalogs.back();
            // Protocol 14 (ADR-0017 Y2): only a VST3 is bridged, by yabridge;
            // VST2 and CLAP are not hosted, natively or under Wine (Y6).
            for (const PluginInfo& p : catalog.plugins) {
                EXPECT(p.bridge == PluginBridge::None || p.format == PluginFormat::Vst3,
                       p.name + " is marked as running under Wine but is not a VST3");
            }
            const model::TrackEdit& track = *s.replica.current().edit->tracks.at(0);
            const PluginInfo* usable = nullptr;
            for (const PluginInfo& p : catalog.plugins) {
                if (p.usable && !p.params.empty() && p.inputs == track.channels &&
                    p.outputs == track.channels) {
                    usable = &p;
                    break;
                }
            }
            StateView& v = s.engine->state();
            model::AddInsert add;
            add.track = track.id;
            add.insert = s.replica.current().next_id;
            add.slot = 2;
            add.plugin = usable != nullptr
                             ? model::PluginRef{static_cast<model::PluginFormat>(usable->format),
                                                usable->id, usable->name, usable->version}
                             : model::PluginRef{model::PluginFormat::Lv2,
                                                "urn:sonora:conformance:absent", "Absent", "0"};
            const uint64_t rev0 = s.replica.current().revision;
            const std::size_t updates = s.inbox.model.size();
            CommandReply r;
            EXPECT(apply(s, add, r), "no reply to AddInsert");

            PluginParameterChange c;
            c.insert = add.insert;
            c.key = usable != nullptr ? usable->params[0].key : std::string("gain");
            if (usable == nullptr) {
                EXPECT(r.result == DispatchResult::NotImplemented ||
                           r.result == DispatchResult::Failed,
                       "an insert of a plugin the catalog does not offer was accepted");
                EXPECT(!r.message.empty(), "a refused insert does not say why");
                EXPECT(s.next_publish(rig_), "nothing published after the refusal");
                EXPECT(s.inbox.model.size() == updates, "a refused insert sent an update");
                EXPECT(!v.track(0).inserts[2].present(), "a refused insert shows in its slot");
                EXPECT(s.await(rig_, s.engine->send(c), r) && r.result != DispatchResult::Ok,
                       "a parameter change for no insert was accepted");
                EXPECT(!r.message.empty(), "a refused parameter change does not say why");
                return ok();
            }

            EXPECT(r.result == DispatchResult::Ok, "AddInsert was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() { return s.replica.current().revision == rev0 + 1; }),
                   "no update for AddInsert: " + s.replica_error);
            EXPECT(s.replica.current().edit->tracks[0]->inserts.size() == 1,
                   "the replica has no insert");
            EXPECT(s.until(rig_, [&]() { return v.track(0).inserts[2].present(); }),
                   "the state block never showed the insert in slot C");
            const InsertSnapshot shown = v.track(0).inserts[2];
            EXPECT((shown.flags & kInsertActive) != 0, "a new insert is not active");
            EXPECT((shown.flags & kInsertBypassed) == 0, "a new insert shows bypassed");

            // A real engine shows the slot while its plug-in host is still
            // starting; a change is only accepted once the host is up, so the
            // test waits for the state block's running flag (an event), not
            // for the insert merely being present.
            EXPECT(s.until(rig_, [&]() { return (v.track(0).inserts[2].flags & kInsertRunning) != 0; }),
                   "the insert's host never showed running in the state block");

            // Parameters by stable key, inside the catalog's range.
            const PluginParam& q = usable->params[0];
            c.value = q.max;
            EXPECT(s.await(rig_, s.engine->send(c), r) && r.result == DispatchResult::Ok,
                   "a parameter change in range was refused: " + r.message);
            c.value = std::numeric_limits<float>::quiet_NaN();
            EXPECT(s.await(rig_, s.engine->send(c), r) && r.result == DispatchResult::Failed,
                   "a NaN parameter value was accepted");
            c.value = q.min;
            c.key = q.key + "-not-a-key";
            EXPECT(s.await(rig_, s.engine->send(c), r) && r.result == DispatchResult::Failed,
                   "a key the plugin does not have was accepted");

            // A value moved in the plugin's own editor reaches every replica
            // as SetInsertParams when the gesture ends, and when the editor
            // closes on a move with no gesture end.
            const auto value_in_replica = [&](const std::string& key, float& out) {
                const model::InsertMix* m = s.replica.current().mix.find_insert(add.insert);
                if (m == nullptr) return false;
                for (const model::ParamValue& p : m->params) {
                    if (p.key != key) continue;
                    out = p.value;
                    return true;
                }
                return false;
            };
            const float moved = q.min + (q.max - q.min) / 4;
            if (rig_.edit_in_plugin_editor(*s.engine, add.insert, q.key, moved, false)) {
                float got = 0.0f;
                EXPECT(s.until(rig_, [&]() { return value_in_replica(q.key, got) && got == moved; }),
                       "a value moved in the plugin's editor never reached the replica");
                const PluginParam& q2 = usable->params.back();
                if (rig_.edit_in_plugin_editor(*s.engine, add.insert, q2.key, q2.max, true)) {
                    EXPECT(s.until(rig_,
                                   [&]() { return value_in_replica(q2.key, got) && got == q2.max; }),
                           "a value moved before the editor closed never reached the replica");
                    EXPECT(value_in_replica(q.key, got) && got == moved,
                           "recording one editor value lost another");
                }
            }

            // FlushPluginState answers after the state it recorded: when the
            // reply arrives, the replica already holds it.
            const std::string digest(64, 'e');
            if (rig_.set_plugin_state(*s.engine, add.insert, digest, 2048)) {
                ModelRequest flush;
                flush.action = ModelAction::FlushPluginState;
                flush.op = std::to_string(add.insert);
                EXPECT(s.await(rig_, s.engine->submit(flush), r) &&
                           r.result == DispatchResult::Ok,
                       "FlushPluginState was refused: " + r.message);
                const model::InsertMix* m = s.replica.current().mix.find_insert(add.insert);
                EXPECT(m != nullptr && m->state && m->state->sha256 == digest &&
                           m->state->bytes == 2048,
                       "the reply to FlushPluginState came before its SetInsertState");
            }

            // Values are mix state: bypass shows, and is not an undo step.
            EXPECT(apply(s, model::SetInsertBypass{add.insert, true}, r) &&
                       r.result == DispatchResult::Ok,
                   "SetInsertBypass was refused: " + r.message);
            EXPECT(s.until(rig_,
                           [&]() { return (v.track(0).inserts[2].flags & kInsertBypassed) != 0; }),
                   "the state block never showed the bypass");

            // A preset load is one undo step, values included (ADR-0393).
            {
                const PluginParam& pp = usable->params.back();
                ModelRequest move;
                EXPECT(apply(s,
                             model::preset_step(add.insert, "Conformance", {{pp.key, pp.min}},
                                                {{pp.key, pp.max}}),
                             r) &&
                           r.result == DispatchResult::Ok,
                       "a preset step was refused: " + r.message);
                float got = 0.0f;
                EXPECT(s.until(rig_, [&]() { return value_in_replica(pp.key, got) && got == pp.max; }),
                       "the preset's value never reached the replica");
                move.action = ModelAction::Undo;
                EXPECT(s.await(rig_, s.engine->submit(move), r) && r.result == DispatchResult::Ok,
                       "undoing the preset failed: " + r.message);
                EXPECT(s.until(rig_, [&]() { return value_in_replica(pp.key, got) && got == pp.min; }),
                       "undo did not put the value back");
                EXPECT(s.replica.current().edit->tracks[0]->inserts.size() == 1,
                       "undoing the preset took the insert too");
                move.action = ModelAction::Redo;
                EXPECT(s.await(rig_, s.engine->submit(move), r) && r.result == DispatchResult::Ok,
                       "redoing the preset failed: " + r.message);
                EXPECT(s.until(rig_, [&]() { return value_in_replica(pp.key, got) && got == pp.max; }),
                       "redo did not set the value again");
                move.action = ModelAction::Undo;
                EXPECT(s.await(rig_, s.engine->submit(move), r) && r.result == DispatchResult::Ok,
                       "undoing the preset again failed: " + r.message);
                EXPECT(s.until(rig_, [&]() { return value_in_replica(pp.key, got) && got == pp.min; }),
                       "the second undo did not put the value back");
            }

            // An occupied slot is refused and changes nothing.
            model::AddInsert again = add;
            again.insert = s.replica.current().next_id;
            const std::size_t before = s.inbox.model.size();
            EXPECT(apply(s, again, r) && r.result == DispatchResult::Failed,
                   "an insert onto an occupied slot was accepted");
            EXPECT(s.next_publish(rig_) && s.inbox.model.size() == before,
                   "a refused insert sent an update");

            // Structure is undoable (owner decision O1's default): undo takes
            // the insert out, and its slot empties.
            ModelRequest m;
            m.action = ModelAction::Undo;
            EXPECT(s.await(rig_, s.engine->submit(m), r) && r.result == DispatchResult::Ok,
                   "undo failed");
            EXPECT(s.until(rig_, [&]() {
                       return s.replica.current().edit->tracks[0]->inserts.empty();
                   }),
                   "undo left the insert");
            EXPECT(s.until(rig_, [&]() { return !v.track(0).inserts[2].present(); }),
                   "the state block still shows an undone insert");
            return ok();
        }
    };
    return C(rig, "plugin inserts").go();
}

// PluginFault names an insert by id, and one fault stands per insert: an
// active insert whose plugin is not here (or not hostable at all) has one,
// an inactive one has none, and leaving the chain (removed, made inactive,
// another session opened) clears it with an empty text. A replayed or
// stale fault would put a red slot on a plugin that is fine.
int check_plugin_faults(Rig& rig) {
    struct C : Check {
        using Check::Check;

        // What a client keeps on screen: the latest text per insert, empty
        // text taking it off.
        static std::map<uint64_t, std::string> standing(const Inbox& in) {
            std::map<uint64_t, std::string> out;
            for (const EngineEvent& e : in.events) {
                if (e.kind != EventKind::PluginFault) continue;
                if (e.text.empty()) {
                    out.erase(e.insert);
                } else {
                    out[e.insert] = e.text;
                }
            }
            return out;
        }

        bool apply(Session& s, const model::Operation& op, CommandReply& r) {
            ModelRequest m;
            std::string error;
            if (!model::encode_operation(op, m.op, error)) return false;
            return s.await(rig_, s.engine->submit(m), r);
        }

        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }), "no snapshot");
            EXPECT(standing(s.inbox).empty(), "a fault stands in a session with no insert");

            // A session holding an active and an inactive insert of a plugin
            // no engine has.
            model::Snapshot doc = s.replica.current();
            const model::PluginRef absent{model::PluginFormat::Lv2,
                                          "urn:sonora:conformance:absent", "Absent", "0"};
            const model::Id active = doc.next_id;
            const model::Id inactive = doc.next_id + 1;
            auto edit = std::make_shared<model::EditState>(*doc.edit);
            auto track = std::make_shared<model::TrackEdit>(*edit->tracks.at(0));
            track->inserts = {model::Insert{active, 0, absent, true},
                              model::Insert{inactive, 5, absent, false}};
            edit->tracks[0] = track;
            doc.edit = edit;
            doc.mix.inserts = {model::InsertMix{active, false, {}, {}},
                               model::InsertMix{inactive, false, {}, {}}};
            doc.next_id += 2;
            ModelRequest load;
            load.action = ModelAction::Load;
            std::string error;
            EXPECT(model::serialize(doc, model::WriteInfo{"conformance", 1}, load.op, error),
                   error);
            load.op = wire::encode_load("", load.op);
            CommandReply r;
            EXPECT(s.await(rig_, s.engine->submit(load), r) && r.result == DispatchResult::Ok,
                   "the session was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() { return standing(s.inbox).count(active) != 0; }),
                   "no PluginFault for the active insert, by its id");
            EXPECT(standing(s.inbox).size() == 1, "an inactive insert has a fault standing");
            const EngineEvent* e = s.last_event(EventKind::PluginFault);
            EXPECT(e != nullptr && e->track == -1 && e->frame == 0,
                   "a PluginFault names its insert by track or slot number");
            EXPECT(mentions(e->text, "Absent"), "the fault does not name the plugin");

            // Removed: cleared. Undone: standing again.
            EXPECT(apply(s, model::RemoveInsert{active}, r) && r.result == DispatchResult::Ok,
                   "RemoveInsert was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() { return standing(s.inbox).empty(); }),
                   "a removed insert's fault still stands");
            ModelRequest undo;
            undo.action = ModelAction::Undo;
            EXPECT(s.await(rig_, s.engine->submit(undo), r) && r.result == DispatchResult::Ok,
                   "undo failed");
            EXPECT(s.until(rig_, [&]() { return standing(s.inbox).count(active) != 0; }),
                   "an insert undo brought back has no fault standing");

            // Out of the chain: cleared.
            EXPECT(apply(s, model::SetInsertActive{active, false}, r) &&
                       r.result == DispatchResult::Ok,
                   "SetInsertActive was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() { return standing(s.inbox).empty(); }),
                   "an inactive insert's fault still stands");

            // Another session: the old one's faults go, the new one's stand.
            EXPECT(apply(s, model::SetInsertActive{active, true}, r) &&
                       r.result == DispatchResult::Ok,
                   "SetInsertActive was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() { return standing(s.inbox).count(active) != 0; }),
                   "an insert made active again has no fault standing");
            model::Snapshot plain = s.replica.current();
            auto plain_edit = std::make_shared<model::EditState>(*plain.edit);
            auto plain_track = std::make_shared<model::TrackEdit>(*plain_edit->tracks.at(0));
            plain_track->inserts.clear();
            plain_edit->tracks[0] = plain_track;
            plain.edit = plain_edit;
            plain.mix.inserts.clear();
            EXPECT(model::serialize(plain, model::WriteInfo{"conformance", 1}, load.op, error),
                   error);
            load.op = wire::encode_load("", load.op);
            EXPECT(s.await(rig_, s.engine->submit(load), r) && r.result == DispatchResult::Ok,
                   "the session without inserts was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() { return standing(s.inbox).empty(); }),
                   "a fault from the session before still stands");
            return ok();
        }
    };
    return C(rig, "plugin faults by insert").go();
}

// FlushPluginState: the request File > Save sends first. With nothing
// running it changes nothing and says Ok; it refuses what is not an
// insert.
int check_flush_plugin_state(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }), "no snapshot");
            ModelRequest flush;
            flush.action = ModelAction::FlushPluginState;
            CommandReply r;
            const std::size_t updates = s.inbox.model.size();
            EXPECT(s.await(rig_, s.engine->submit(flush), r) && r.result == DispatchResult::Ok,
                   "a flush with no insert was refused: " + r.message);
            EXPECT(s.next_publish(rig_) && s.inbox.model.size() == updates,
                   "a flush with nothing to record sent an update");
            flush.op = "12x";
            EXPECT(s.await(rig_, s.engine->submit(flush), r) && r.result == DispatchResult::Failed,
                   "a flush of \"12x\" was accepted");
            EXPECT(mentions(r.message, "not an insert id"), "the refusal does not say why");
            flush.op = std::to_string(s.replica.current().next_id + 100);
            EXPECT(s.await(rig_, s.engine->submit(flush), r) && r.result == DispatchResult::Failed,
                   "a flush of an insert no track holds was accepted");
            EXPECT(mentions(r.message, "is not on any track"), "the refusal does not say why");
            return ok();
        }
    };
    return C(rig, "flush plugin state").go();
}

// ADR-0018 §2, §4 (protocol 16): a Load that names its session file moves
// the engine into that file's folder. The SessionFolder event says so, and
// a take recorded after the Load is in the loaded session's "Audio Files/",
// numbered from that folder. A Load during a take is refused and the folder
// stays, as for a path that is no session file or is not absolute.
int check_load_enters_its_folder(Rig& rig) {
    struct C : Check {
        using Check::Check;

        static std::string folder(const Inbox& in) {
            for (auto it = in.events.rbegin(); it != in.events.rend(); ++it) {
                if (it->kind == EventKind::SessionFolder) return it->text;
            }
            return {};
        }

        int go() {
            namespace fs = std::filesystem;
            static int n = 0;
            std::error_code ec;
            const fs::path root = fs::temp_directory_path(ec) /
                                  ("sonora-conformance-folder-" + std::to_string(
                                       reinterpret_cast<std::uintptr_t>(this)) + "-" +
                                   std::to_string(n++));
            fs::remove_all(root, ec);
            struct Gone {
                fs::path p;
                ~Gone() {
                    std::error_code e;
                    fs::remove_all(p, e);
                }
            } gone{root};
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }), "no snapshot");
            StateView& v = s.engine->state();

            // The session as the interface's File > Open finds it: its file
            // on disk, the same bytes in the Load.
            model::Snapshot song = s.replica.current();
            song.settings.name = "Song";
            std::string bytes, error;
            EXPECT(model::serialize(song, model::WriteInfo{"conformance", 1}, bytes, error), error);
            const fs::path dir = root / "Song";
            const fs::path file = dir / "Song.sonora";
            fs::create_directories(dir, ec);
            {
                std::ofstream out(file, std::ios::binary);
                out << bytes;
            }
            EXPECT(fs::is_regular_file(file, ec), "the session file could not be written");
            ModelRequest load;
            load.action = ModelAction::Load;
            load.op = wire::encode_load(file.string(), bytes);
            CommandReply r;
            EXPECT(s.await(rig_, s.engine->submit(load), r) && r.result == DispatchResult::Ok,
                   "the session was refused: " + r.message);
            const std::string expected = dir.lexically_normal().string();
            EXPECT(s.until(rig_, [&]() { return folder(s.inbox) == expected; }),
                   "no SessionFolder naming " + expected + " after the Load, but \"" +
                       folder(s.inbox) + "\"");

            EXPECT(s.await(rig_, s.command("track.toggle_arm", 0), r) &&
                       r.result == DispatchResult::Ok,
                   "arming failed: " + r.message);
            EXPECT(s.next_publish(rig_), "nothing published after arming");
            const int32_t take = v.transport().take;
            EXPECT(take == 1, "the next take is " + std::to_string(take) +
                                  ", not the empty folder's first");
            EXPECT(s.await(rig_, s.command("transport.record"), r) &&
                       r.result == DispatchResult::Ok,
                   "record failed: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       return v.transport().state == TransportState::Recording &&
                              v.transport().playhead > 0;
                   }),
                   "the take never ran");

            // A take belongs to the session it was started in.
            const std::size_t announced = s.count_events(EventKind::SessionFolder);
            fs::create_directories(root / "Other", ec);
            {
                std::ofstream out(root / "Other" / "Other.sonora", std::ios::binary);
                out << bytes;
            }
            load.op = wire::encode_load((root / "Other" / "Other.sonora").string(), bytes);
            EXPECT(s.await(rig_, s.engine->submit(load), r) && r.result == DispatchResult::Failed,
                   "a session was opened during a take");
            EXPECT(mentions(r.message, "stop recording before opening another session"),
                   "the refusal does not say why");

            EXPECT(s.await(rig_, s.command("transport.stop"), r) &&
                       r.result == DispatchResult::Ok,
                   "stop failed: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       return v.transport().state == TransportState::Stopped &&
                              v.transport().take == take + 1;
                   }),
                   "the take did not end");
            const int files = rig_.take_files_in(*s.engine, expected, take);
            if (files >= 0) {
                EXPECT(files > 0, "take " + std::to_string(take) + " is not in " + expected +
                                      "/Audio Files");
                EXPECT(rig_.take_files_in(*s.engine, (root / "Other").string(), take) == 0,
                       "the take is in the folder of the session refused");
            }

            // Refusals keep the folder.
            load.op = wire::encode_load((root / "Nowhere" / "Nowhere.sonora").string(), bytes);
            EXPECT(s.await(rig_, s.engine->submit(load), r) && r.result == DispatchResult::Failed,
                   "a Load naming no file was accepted");
            EXPECT(mentions(r.message, "no session file"), "the refusal does not say why");
            load.op = wire::encode_load("Song.sonora", bytes);
            EXPECT(s.await(rig_, s.engine->submit(load), r) && r.result == DispatchResult::Failed,
                   "a Load naming a relative path was accepted");
            EXPECT(mentions(r.message, "absolute path"), "the refusal does not say why");
            EXPECT(s.next_publish(rig_), "nothing published after the refusals");
            EXPECT(s.count_events(EventKind::SessionFolder) == announced &&
                       folder(s.inbox) == expected,
                   "a refused Load moved the session folder");
            if (files < 0) return skip("the rig cannot tell where a take was written");
            return ok();
        }
    };
    return C(rig, "load enters its session folder").go();
}

// ADR-0018 §3 (protocol 20): an untitled folder with takes and no session
// file, an unsaved recording, is opened by a Load that names the folder.
// It stays untitled, so its first Save renames it to the folder the Save
// names, takes and all; refused while a take is being written to it. A
// folder that holds a session file is opened by that file instead.
int check_unsaved_recording_is_opened_and_named(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            namespace fs = std::filesystem;
            static int n = 0;
            std::error_code ec;
            const fs::path root = fs::temp_directory_path(ec) /
                                  ("sonora-conformance-unsaved-" + std::to_string(
                                       reinterpret_cast<std::uintptr_t>(this)) + "-" +
                                   std::to_string(n++));
            fs::remove_all(root, ec);
            struct Gone {
                fs::path p;
                ~Gone() {
                    std::error_code e;
                    fs::remove_all(p, e);
                }
            } gone{root};
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }), "no snapshot");
            StateView& v = s.engine->state();
            const auto folder = [&]() -> std::pair<std::string, uint32_t> {
                const EngineEvent* e = s.last_event(EventKind::SessionFolder);
                return e == nullptr ? std::make_pair(std::string(), 0u) : std::make_pair(e->text, e->flags);
            };

            std::string bytes, error;
            EXPECT(model::serialize(s.replica.current(), model::WriteInfo{"conformance", 1}, bytes,
                                    error),
                   error);
            const fs::path recording = root / "Untitled 7";
            fs::create_directories(recording / "Audio Files", ec);
            fs::create_directories(root / "Saved", ec);
            {
                std::ofstream out(root / "Saved" / "Saved.sonora", std::ios::binary);
                out << bytes;
            }
            ModelRequest load;
            load.action = ModelAction::Load;
            CommandReply r;
            load.op = wire::encode_load((root / "Saved").string(), bytes);
            EXPECT(s.await(rig_, s.engine->submit(load), r) && r.result == DispatchResult::Failed,
                   "a folder with a session file was opened as an unsaved recording");
            EXPECT(mentions(r.message, "Saved.sonora"), "the refusal does not name the file to open");

            // Entered untitled, any directory would be renamed by the first
            // Save: one that is not a session folder is refused untouched.
            const fs::path plain = root / "Music";
            fs::create_directories(plain, ec);
            load.op = wire::encode_load(plain.string(), bytes);
            EXPECT(s.await(rig_, s.engine->submit(load), r) && r.result == DispatchResult::Failed,
                   "a directory that is not a session folder was opened as an unsaved recording");
            EXPECT(mentions(r.message, "not a session folder"),
                   "the refusal does not say why: " + r.message);
            EXPECT(!fs::exists(plain / "Audio Files", ec),
                   "the refused Load made \"Audio Files\" in " + plain.string());

            load.op = wire::encode_load(recording.string(), bytes);
            EXPECT(s.await(rig_, s.engine->submit(load), r) && r.result == DispatchResult::Ok,
                   "the unsaved recording was refused: " + r.message);
            const std::string at = recording.lexically_normal().string();
            EXPECT(s.until(rig_, [&]() { return folder().first == at; }),
                   "no SessionFolder naming " + at + ", but \"" + folder().first + "\"");
            EXPECT((folder().second & kFolderUntitled) != 0, "the recording's folder is not untitled");

            // A folder cannot be renamed into itself: a Save inside the
            // untitled folder writes there, as told, and names nothing.
            {
                const fs::path inside = recording / "Sub" / "Sub.sonora";
                ModelRequest save;
                save.action = ModelAction::Save;
                save.op = wire::encode_save(inside.string(), bytes);
                EXPECT(s.await(rig_, s.engine->submit(save), r) && r.result == DispatchResult::Ok,
                       "a save inside the untitled folder was refused: " + r.message);
                EXPECT(fs::is_regular_file(inside, ec), "no session file at " + inside.string());
                EXPECT(folder().first == at && (folder().second & kFolderUntitled) != 0,
                       "a save inside the untitled folder renamed it");
            }

            EXPECT(s.await(rig_, s.command("track.toggle_arm", 0), r) &&
                       r.result == DispatchResult::Ok,
                   "arming failed: " + r.message);
            EXPECT(s.next_publish(rig_), "nothing published after arming");
            const int32_t take = v.transport().take;
            EXPECT(s.await(rig_, s.command("transport.record"), r) &&
                       r.result == DispatchResult::Ok,
                   "record failed: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       return v.transport().state == TransportState::Recording &&
                              v.transport().playhead > 0;
                   }),
                   "the take never ran");
            const fs::path file = root / "Named" / "Named.sonora";
            ModelRequest save;
            save.action = ModelAction::Save;
            save.op = wire::encode_save(file.string(), bytes);
            EXPECT(s.await(rig_, s.engine->submit(save), r) && r.result == DispatchResult::Failed,
                   "the session was named during a take");
            EXPECT(mentions(r.message, "stop recording to name the session") &&
                       mentions(r.message, "Untitled 7"),
                   "the refusal does not say why: " + r.message);
            EXPECT(!fs::exists(root / "Named", ec), "a refused naming left a folder");
            EXPECT(s.await(rig_, s.command("transport.stop"), r) &&
                       r.result == DispatchResult::Ok,
                   "stop failed: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       return v.transport().state == TransportState::Stopped &&
                              v.transport().take == take + 1;
                   }),
                   "the take did not end");

            EXPECT(s.await(rig_, s.engine->submit(save), r) && r.result == DispatchResult::Ok,
                   "the first save was refused: " + r.message);
            const std::string named = (root / "Named").lexically_normal().string();
            EXPECT(s.until(rig_, [&]() { return folder().first == named; }),
                   "no SessionFolder naming " + named + " after the first save, but \"" +
                       folder().first + "\"");
            EXPECT((folder().second & kFolderUntitled) == 0, "the named folder is still untitled");
            EXPECT(fs::is_regular_file(file, ec), "the session file is not in the named folder");
            EXPECT(!fs::exists(recording, ec), "the untitled folder is still there");
            const int files = rig_.take_files_in(*s.engine, named, take);
            if (files < 0) return skip("the rig cannot tell where a take was written");
            EXPECT(files > 0, "take " + std::to_string(take) + " did not move to " + named);
            return ok();
        }
    };
    return C(rig, "an unsaved recording is opened by its folder and named by its first save").go();
}

// Save (protocol 11): the session file is in place when the reply says Ok;
// what is not a session file, and a path that is not absolute, are refused.
int check_save(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            namespace fs = std::filesystem;
            static int n = 0;
            std::error_code ec;
            const fs::path root = fs::temp_directory_path(ec) /
                                  ("sonora-conformance-save-" + std::to_string(
                                       reinterpret_cast<std::uintptr_t>(this)) + "-" +
                                   std::to_string(n++));
            fs::remove_all(root, ec);
            struct Gone {
                fs::path p;
                ~Gone() {
                    std::error_code e;
                    fs::remove_all(p, e);
                }
            } gone{root};
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }), "no snapshot");
            model::WriteInfo info{"conformance", 1};
            std::string bytes, error;
            EXPECT(model::serialize(s.replica.current(), info, bytes, error), error);
            const fs::path file = root / "Conf" / "Conf.sonora";
            ModelRequest save;
            save.action = ModelAction::Save;
            save.op = wire::encode_save(file.string(), bytes);
            CommandReply r;
            EXPECT(s.await(rig_, s.engine->submit(save), r) && r.result == DispatchResult::Ok,
                   "a save was refused: " + r.message);
            std::ifstream in(file, std::ios::binary);
            std::stringstream got;
            got << in.rdbuf();
            EXPECT(got.str() == bytes, "the session file does not hold what was saved");
            save.op = wire::encode_save(file.string(), "{not json");
            EXPECT(s.await(rig_, s.engine->submit(save), r) && r.result == DispatchResult::Failed,
                   "a save of what is not a session file was accepted");
            save.op = wire::encode_save("Conf.sonora", bytes);
            EXPECT(s.await(rig_, s.engine->submit(save), r) && r.result == DispatchResult::Failed,
                   "a save to a relative path was accepted");
            EXPECT(mentions(r.message, "absolute path"), "the refusal does not say why");
            return ok();
        }
    };
    return C(rig, "save").go();
}

// Save As and Save Copy In (protocol 29; ADR-0018 §5, update of
// 2026-10-27). Save As makes a new folder holding the session file and the
// old folder's media, moves the session there (the SessionFolder event
// before the reply), and leaves the old folder as it was; a take recorded
// after it is in the new folder. Save Copy In writes a copy and the session
// stays. Refused: during a take, into a folder that is not empty, without
// the audio unless a copy, and with a flag the engine does not know.
int check_save_as(Rig& rig) {
    struct C : Check {
        using Check::Check;

        static std::string folder(const Inbox& in) {
            for (auto it = in.events.rbegin(); it != in.events.rend(); ++it) {
                if (it->kind == EventKind::SessionFolder) return it->text;
            }
            return {};
        }
        static std::string read(const std::filesystem::path& p) {
            std::ifstream in(p, std::ios::binary);
            std::stringstream got;
            got << in.rdbuf();
            return got.str();
        }

        int go() {
            namespace fs = std::filesystem;
            static int n = 0;
            std::error_code ec;
            const fs::path root = fs::temp_directory_path(ec) /
                                  ("sonora-conformance-save-as-" + std::to_string(
                                       reinterpret_cast<std::uintptr_t>(this)) + "-" +
                                   std::to_string(n++));
            fs::remove_all(root, ec);
            struct Gone {
                fs::path p;
                ~Gone() {
                    std::error_code e;
                    fs::remove_all(p, e);
                }
            } gone{root};
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }), "no snapshot");
            StateView& v = s.engine->state();

            model::Snapshot song = s.replica.current();
            song.settings.name = "Old";
            std::string bytes, error;
            EXPECT(model::serialize(song, model::WriteInfo{"conformance", 1}, bytes, error), error);
            const fs::path old = root / "Old";
            fs::create_directories(old / "Audio Files", ec);
            {
                std::ofstream out(old / "Old.sonora", std::ios::binary);
                out << bytes;
                std::ofstream media(old / "Audio Files" / "notes.txt", std::ios::binary);
                media << "a file of the session";
            }
            ModelRequest load;
            load.action = ModelAction::Load;
            load.op = wire::encode_load((old / "Old.sonora").string(), bytes);
            CommandReply r;
            EXPECT(s.await_work(rig_, s.engine->submit(load), r) && r.result == DispatchResult::Ok,
                   "the session was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() { return folder(s.inbox) == old.lexically_normal().string(); }),
                   "no SessionFolder naming " + old.string());

            const fs::path moved = root / "New";
            const fs::path file = moved / "New.sonora";
            ModelRequest as;
            as.action = ModelAction::SaveAs;
            as.op = wire::encode_save_as(file.string(), 0, bytes);
            EXPECT(s.await_work(rig_, s.engine->submit(as), r) && r.result == DispatchResult::Ok,
                   "a Save As was refused: " + r.message);
            const std::string expected = moved.lexically_normal().string();
            EXPECT(folder(s.inbox) == expected,
                   "the reply came before a SessionFolder naming " + expected + ", the last was \"" +
                       folder(s.inbox) + "\"");
            EXPECT(read(file) == bytes, "the new folder does not hold the session file");
            EXPECT(read(moved / "Audio Files" / "notes.txt") == "a file of the session",
                   "the new folder does not hold the old one's media");
            EXPECT(read(old / "Old.sonora") == bytes &&
                       read(old / "Audio Files" / "notes.txt") == "a file of the session",
                   "the old folder was changed");

            // Save Copy In, without the audio: written, and the session stays.
            const std::size_t announced = s.count_events(EventKind::SessionFolder);
            const fs::path copy = root / "Copy" / "Copy.sonora";
            as.op = wire::encode_save_as(copy.string(), kSaveAsCopy | kSaveAsNoAudio, bytes);
            EXPECT(s.await_work(rig_, s.engine->submit(as), r) && r.result == DispatchResult::Ok,
                   "a Save Copy In was refused: " + r.message);
            EXPECT(read(copy) == bytes, "the copy does not hold the session file");
            EXPECT(!fs::exists(copy.parent_path() / "Audio Files" / "notes.txt", ec),
                   "a copy without the audio holds it");
            EXPECT(s.count_events(EventKind::SessionFolder) == announced && folder(s.inbox) == expected,
                   "a Save Copy In moved the session");

            // Refusals.
            as.op = wire::encode_save_as((old / "Old.sonora").string(), kSaveAsCopy, bytes);
            EXPECT(s.await_work(rig_, s.engine->submit(as), r) && r.result == DispatchResult::Failed,
                   "a Save Copy In over a folder that is not empty was accepted");
            as.op = wire::encode_save_as((root / "Bare" / "Bare.sonora").string(), kSaveAsNoAudio, bytes);
            EXPECT(s.await_work(rig_, s.engine->submit(as), r) && r.result == DispatchResult::Failed,
                   "a Save As without the audio was accepted");
            EXPECT(!fs::exists(root / "Bare", ec), "a refused Save As made its folder");
            as.op = wire::encode_save_as((root / "Odd" / "Odd.sonora").string(), 1u << 7, bytes);
            EXPECT(s.await_work(rig_, s.engine->submit(as), r) && r.result == DispatchResult::Failed,
                   "a Save As with an unknown flag was accepted");

            // A take after the Save As lands in the new folder; none during one.
            EXPECT(s.await(rig_, s.command("track.toggle_arm", 0), r) &&
                       r.result == DispatchResult::Ok,
                   "arming failed: " + r.message);
            EXPECT(s.next_publish(rig_), "nothing published after arming");
            const int32_t take = v.transport().take;
            EXPECT(s.await(rig_, s.command("transport.record"), r) &&
                       r.result == DispatchResult::Ok,
                   "record failed: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       return v.transport().state == TransportState::Recording &&
                              v.transport().playhead > 0;
                   }),
                   "the take never ran");
            as.op = wire::encode_save_as((root / "During" / "During.sonora").string(), 0, bytes);
            EXPECT(s.await_work(rig_, s.engine->submit(as), r) && r.result == DispatchResult::Failed,
                   "a Save As during a take was accepted");
            EXPECT(mentions(r.message, "stop recording"), "the refusal does not say why");
            EXPECT(s.await(rig_, s.command("transport.stop"), r) &&
                       r.result == DispatchResult::Ok,
                   "stop failed: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       return v.transport().state == TransportState::Stopped &&
                              v.transport().take == take + 1;
                   }),
                   "the take did not end");
            const int files = rig_.take_files_in(*s.engine, expected, take);
            if (files < 0) return skip("the rig cannot tell where a take was written");
            EXPECT(files > 0, "take " + std::to_string(take) + " is not in " + expected + "/Audio Files");
            EXPECT(rig_.take_files_in(*s.engine, old.string(), take) == 0,
                   "the take is in the folder the session left");
            return ok();
        }
    };
    return C(rig, "save as").go();
}

int check_take_failed(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            if (!rig_.set_takes_fail(*s.engine, true)) {
                return skip("this rig cannot make a take fail");
            }
            StateView& v = s.engine->state();
            CommandReply r;
            EXPECT(s.await(rig_, s.command("track.toggle_arm", 0), r) &&
                       r.result == DispatchResult::Ok,
                   "arming failed");
            EXPECT(s.next_publish(rig_), "nothing published");
            const int32_t take = v.transport().take;
            EXPECT(s.await(rig_, s.command("transport.record"), r) &&
                       r.result == DispatchResult::Ok,
                   "record failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return s.last_event(EventKind::TakeFailed) != nullptr; }),
                   "no TakeFailed event");
            const EngineEvent e = *s.last_event(EventKind::TakeFailed);
            EXPECT(e.frame == static_cast<uint64_t>(take), "TakeFailed names another take");
            EXPECT(mentions(e.text, ("take " + std::to_string(take)).c_str()) &&
                       mentions(e.text, "stop the take"),
                   "TakeFailed does not say which take and what to do");
            EXPECT(s.until(rig_, [&]() {
                       return (v.transport().health_flags & kHealthTakeFailed) != 0;
                   }),
                   "the state block never showed the take failed");
            // Said once per take, not on every check.
            EXPECT(s.next_publish(rig_) && s.next_publish(rig_), "nothing published");
            EXPECT(s.count_events(EventKind::TakeFailed) == 1, "TakeFailed said more than once");

            EXPECT(s.await(rig_, s.command("transport.stop"), r), "no reply to stop");
            EXPECT(r.result == DispatchResult::Failed && !r.message.empty(),
                   "stopping a failed take did not report it");
            EXPECT(s.until(rig_, [&]() {
                       return v.transport().state == TransportState::Stopped;
                   }),
                   "a failed take did not stop");
            // The flag stays until a take records cleanly.
            EXPECT(s.next_publish(rig_), "nothing published");
            EXPECT((v.transport().health_flags & kHealthTakeFailed) != 0,
                   "the failure was forgotten before a clean take");

            EXPECT(rig_.set_takes_fail(*s.engine, false), "the rig cannot undo the failure");
            EXPECT(s.await(rig_, s.command("transport.record"), r) &&
                       r.result == DispatchResult::Ok,
                   "the next take did not start: " + r.message);
            EXPECT(s.until(rig_, [&]() {
                       return s.count_events(EventKind::TakeFailed) == 2 &&
                              (v.transport().health_flags & kHealthTakeFailed) == 0;
                   }),
                   "a clean take did not clear the failure");
            const EngineEvent cleared = *s.last_event(EventKind::TakeFailed);
            EXPECT(cleared.text.empty(), "the clearing event carries text");
            EXPECT(cleared.frame == static_cast<uint64_t>(take + 1), "it names another take");
            EXPECT(s.await(rig_, s.command("transport.stop"), r) &&
                       r.result == DispatchResult::Ok,
                   "the clean take did not stop cleanly: " + r.message);
            return ok();
        }
    };
    return C(rig, "a failed take").go();
}

// Inputs that go away are said with a reason and shown on the state block,
// per track and as a health flag; when they come back, both clear.
int check_inputs_missing(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            StateView& v = s.engine->state();
            // The interface's channels: at least the document's tracks, and
            // the engine registers its capacity (ADR-0271).
            const uint32_t n = document_tracks(s.engine->hello());
            EXPECT(s.until(rig_, [&]() {
                       const TransportSnapshot t = v.transport();
                       return t.inputs_connected >= n && (t.health_flags & kHealthNoInputs) == 0;
                   }),
                   "the inputs are not connected at the start");
            if (!rig_.set_inputs_present(*s.engine, false)) {
                return skip("this rig cannot take the inputs away");
            }
            EXPECT(s.until(rig_, [&]() {
                       const EngineEvent* e = s.last_event(EventKind::InputsMissing);
                       return e != nullptr && !e->text.empty();
                   }),
                   "no InputsMissing event with a reason");
            EXPECT(s.until(rig_, [&]() {
                       const TransportSnapshot t = v.transport();
                       return t.inputs_connected == 0 && (t.health_flags & kHealthNoInputs) != 0;
                   }),
                   "the state block never showed the inputs gone");
            for (uint32_t i = 0; i < n; ++i) {
                EXPECT(!v.track(i).input_connected(), "a track still shows its input");
            }
            EXPECT(rig_.set_inputs_present(*s.engine, true), "the rig cannot bring them back");
            EXPECT(s.until(rig_, [&]() {
                       const EngineEvent* e = s.last_event(EventKind::InputsMissing);
                       const TransportSnapshot t = v.transport();
                       return e != nullptr && e->text.empty() && t.inputs_connected >= n &&
                              (t.health_flags & kHealthNoInputs) == 0;
                   }),
                   "the inputs came back and the interface was not told");
            for (uint32_t i = 0; i < n; ++i) {
                EXPECT(v.track(i).input_connected(), "a track does not show its input back");
            }
            return ok();
        }
    };
    return C(rig, "inputs missing").go();
}

int check_peaks(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            if (!rig_.has_signal()) return skip("no signal on this rig's inputs");
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            StateView& a = s.engine->state();
            StateView b = a;   // a second reader, cursor of its own
            const uint64_t hb = a.transport().heartbeat;
            EXPECT(s.until(rig_, [&]() { return a.transport().heartbeat >= hb + 3; }),
                   "nothing published");
            const float pa = a.take_peak(0);
            const float pb = b.take_peak(0);
            EXPECT(pa > 0.0f, "the first reader saw no peak");
            EXPECT(pb > 0.0f, "the first reader's read took the second reader's peak");
            EXPECT(pb >= pa, "the second reader saw less over a longer span");
            return ok();
        }
    };
    return C(rig, "peak cursors per reader").go();
}

int check_alive(Rig& rig) {
    struct C : Check {
        using Check::Check;
        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            StateView& v = s.engine->state();
            const uint64_t hb = v.transport().heartbeat;
            EXPECT(s.until(rig_, [&]() { return v.transport().heartbeat > hb; }),
                   "the heartbeat does not move");
            EXPECT(v.engine_alive(rig_.now_ns()), "a live engine reads as dead");
            EXPECT(!v.transport().stale, "an idle engine's state reads as stale");

            rig_.kill(*s.engine);
            const uint64_t timeout =
                std::max(StateView::kMinAliveTimeoutNs, 10 * v.publish_period_ns());
            // Let the reader see the last beat, then the silence.
            s.engine->poll(s.inbox);
            (void)v.engine_alive(rig_.now_ns());
            const uint64_t until = rig_.now_ns() + timeout + timeout / 2;
            while (rig_.now_ns() < until) {
                s.engine->poll(s.inbox);
                (void)v.engine_alive(rig_.now_ns());
                rig_.wait_ns(20'000'000);
            }
            EXPECT(!v.engine_alive(rig_.now_ns()), "a dead engine reads as alive");
            const std::size_t replies = s.inbox.replies.size();
            s.command("track.arm_all");
            for (int i = 0; i < 10; ++i) {
                s.engine->poll(s.inbox);
                rig_.wait_ns(kStepNs);
            }
            EXPECT(s.inbox.replies.size() == replies, "a dead engine replied");
            return ok();
        }
    };
    return C(rig, "heartbeat and engine death").go();
}

// A take on disk the open session does not name is offered at the open,
// never placed silently (session-format.md, "Crash recovery"): one
// RecoveryOffer standing, naming the file. Every take in the session's
// folder is the session's (ADR-0018 §6): one recorded under another name
// and id, as a renamed session's or a copied folder's is, is offered too.
// Left,
// the offer is withdrawn and the document remembers the take as left, so
// an open of the session as it now is offers nothing; the file is never
// deleted, and an open of the session from before still offers it. Placed,
// the take is on the track its header names, at its TimeReference, as one
// undo step.
int check_recovery_offer(Rig& rig) {
    struct C : Check {
        using Check::Check;

        // The offer a client shows: the latest RecoveryOffer's text.
        static std::string offer(const Inbox& in) {
            for (auto it = in.events.rbegin(); it != in.events.rend(); ++it) {
                if (it->kind == EventKind::RecoveryOffer) return it->text;
            }
            return {};
        }

        bool open_again(Session& s, const model::Snapshot& doc, CommandReply& r) {
            ModelRequest load;
            load.action = ModelAction::Load;
            std::string error;
            if (!model::serialize(doc, model::WriteInfo{"conformance", 1}, load.op, error)) {
                return false;
            }
            load.op = wire::encode_load("", load.op);
            return s.await(rig_, s.engine->submit(load), r) && r.result == DispatchResult::Ok;
        }

        static const model::Region* take_region(const model::Snapshot& doc, model::Id track) {
            for (const auto& t : doc.edit->tracks) {
                if (t->id != track) continue;
                for (const auto& p : t->playlists) {
                    if (p->id != t->active_playlist) continue;
                    for (const model::Region& r : p->regions) {
                        if (r.name == "Audio 1_07") return &r;
                    }
                }
            }
            return nullptr;
        }

        int go() {
            Session s;
            EXPECT(s.open(rig_), "connect failed: " + s.error);
            EXPECT(s.until(rig_, [&]() { return s.replica.synced(); }), "no snapshot");
            const model::Snapshot doc = s.replica.current();
            const model::Id track = doc.edit->tracks.at(0)->id;
            const std::string name = doc.settings.name;
            const std::string id = doc.settings.session_id;
            EXPECT(!id.empty(), "the engine's document has no session id");
            if (!rig_.leave_orphan_take(*s.engine, "Audio 1_07.wav", name, id, 7, track, 48000,
                                        4800)) {
                return skip("this rig cannot leave a take on disk");
            }
            // Recorded before the session was renamed, under another id.
            const std::string other = id == "00000000-0000-4000-8000-000000000001"
                                          ? "00000000-0000-4000-8000-000000000002"
                                          : "00000000-0000-4000-8000-000000000001";
            EXPECT(rig_.leave_orphan_take(*s.engine, "Audio 2_08.wav", name + " (old name)", other,
                                          8, track, 0, 4800),
                   "the rig left one take and not the other");
            EXPECT(offer(s.inbox).empty(), "an offer stands before the session was opened again");

            CommandReply r;
            EXPECT(open_again(s, doc, r), "the session was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() { return !offer(s.inbox).empty(); }),
                   "no RecoveryOffer at the open");
            const EngineEvent* e = s.last_event(EventKind::RecoveryOffer);
            EXPECT(mentions(e->text, "Audio 1_07.wav"), "the offer does not name the take");
            EXPECT(mentions(e->text, "Audio 2_08.wav"),
                   "a take in the session's folder under another name is not offered");
            EXPECT(e->frame == 2, "the offer does not count its takes");
            EXPECT(take_region(s.replica.current(), track) == nullptr,
                   "the take was placed before the operator said so");

            // Left: withdrawn, nothing placed, and remembered.
            EXPECT(s.await(rig_, s.command("session.leave_recovered"), r) &&
                       r.result == DispatchResult::Ok,
                   "session.leave_recovered failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return offer(s.inbox).empty(); }),
                   "the offer still stands after it was left");
            const auto left = [&]() {
                const auto& l = s.replica.current().settings.left_takes;
                return l == std::vector<std::string>{"Audio Files/Audio 1_07.wav",
                                                     "Audio Files/Audio 2_08.wav"};
            };
            EXPECT(s.until(rig_, left), "the document does not remember the take as left");
            EXPECT(take_region(s.replica.current(), track) == nullptr,
                   "leaving the take placed it");
            EXPECT(s.await(rig_, s.command("session.place_recovered"), r) &&
                       r.result == DispatchResult::Failed,
                   "placing with no offer standing was not refused");

            // The session as it now is, opened again: nothing to offer. The
            // offer would be sent before the open's reply.
            const model::Snapshot after = s.replica.current();
            const std::size_t offers_before = s.inbox.events.size();
            EXPECT(open_again(s, after, r), "the session was refused: " + r.message);
            for (std::size_t i = offers_before; i < s.inbox.events.size(); ++i) {
                const EngineEvent& ev = s.inbox.events[i];
                EXPECT(ev.kind != EventKind::RecoveryOffer || ev.text.empty(),
                       "a take left at one open is offered again at the next");
            }

            // The session from before it was left: offered again, then placed.
            EXPECT(open_again(s, doc, r), "the session was refused: " + r.message);
            EXPECT(s.until(rig_, [&]() { return !offer(s.inbox).empty(); }),
                   "a session that did not leave the take is not offered it");
            EXPECT(s.await(rig_, s.command("session.place_recovered"), r) &&
                       r.result == DispatchResult::Ok,
                   "session.place_recovered failed: " + r.message);
            EXPECT(s.until(rig_, [&]() { return take_region(s.replica.current(), track) != nullptr; }),
                   "the placed take is not on its track");
            const model::Region* placed = take_region(s.replica.current(), track);
            EXPECT(placed->position == 48000 && placed->length == 4800,
                   "the take is not at its TimeReference, its length on disk");
            const model::Source* src =
                s.replica.current().sources->find(placed->channels.at(0).source);
            EXPECT(src != nullptr && src->path == "Audio Files/Audio 1_07.wav",
                   "the region does not play the take's file");
            EXPECT(s.until(rig_, [&]() { return offer(s.inbox).empty(); }),
                   "the offer still stands after the takes were placed");

            // One step per take: take 8's, then this one's.
            ModelRequest undo;
            undo.action = ModelAction::Undo;
            for (int step = 0; step < 2; ++step) {
                EXPECT(s.await(rig_, s.engine->submit(undo), r) && r.result == DispatchResult::Ok,
                       "the placement could not be undone: " + r.message);
            }
            EXPECT(s.until(rig_, [&]() { return take_region(s.replica.current(), track) == nullptr; }),
                   "undo left the take on the timeline");
            EXPECT(!s.inbox.model.empty() && s.inbox.model.back().label == "Place Recovered Takes",
                   "the undo step is not named for the placement");
            return ok();
        }
    };
    return C(rig, "recovery offer").go();
}

}  // namespace

int run(Rig& rig) {
    int failures = 0;
    failures += check_hello(rig);
    failures += check_version_mismatch(rig);
    failures += check_dispatch_results(rig);
    failures += check_arming(rig);
    failures += check_take(rig);
    failures += check_play(rig);
    failures += check_record_ready(rig);
    failures += check_locate(rig);
    failures += check_click(rig);
    failures += check_loop_toggle(rig);
    failures += check_latency_probe(rig);
    failures += check_loop_record_mode(rig);
    failures += check_punch_and_rolls(rig);
    failures += check_punch_on_the_fly(rig);
    failures += check_parameters(rig);
    failures += check_mix(rig);
    failures += check_input_monitor(rig);
    failures += check_model(rig);
    failures += check_compound(rig);
    failures += check_sends(rig);
    failures += check_live_send_rides(rig);
    failures += check_output_routing(rig);
    failures += check_insert_key(rig);
    failures += check_automation(rig);
    failures += check_duplicate_automation(rig);
    failures += check_track_structure(rig);
    failures += check_track_structure_while_closing(rig);
    failures += check_track_structure_while_starting(rig);
    failures += check_playlists_during_take(rig);
    failures += check_load(rig);
    failures += check_load_in_parts(rig);
    failures += check_inserts(rig);
    failures += check_plugin_faults(rig);
    failures += check_flush_plugin_state(rig);
    failures += check_save(rig);
    failures += check_save_as(rig);
    failures += check_load_enters_its_folder(rig);
    failures += check_unsaved_recording_is_opened_and_named(rig);
    failures += check_recovery_offer(rig);
    failures += check_take_failed(rig);
    failures += check_inputs_missing(rig);
    failures += check_peaks(rig);
    failures += check_alive(rig);
    failures += check_about(rig);
    failures += check_playback_only(rig);
    failures += check_plugin_files(rig);
    return failures;
}

}  // namespace sonora::api::conformance
