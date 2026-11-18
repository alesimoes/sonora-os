// SPDX-License-Identifier: GPL-3.0-or-later
//
// sonora-engine: the recording core, a headless process (ADR-0007 §3, M7).
// Every interface is a client on its control socket: the Qt UI, sonora-tui,
// tools. On a terminal it starts sonora-tui beside itself as a child
// process, so the appliance's tty still shows an interface; the engine and
// the take do not depend on that child, which is restarted if it dies.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <unistd.h>

#include "sonora/active_folder.h"
#include "sonora/api/loop_preview.h"
#include "sonora/api/state_block.h"
#include "sonora/audio_backend.h"
#include "sonora/closed_take.h"
#include "sonora/control_socket_server.h"
#include "sonora/device_policy.h"
#include "sonora/engine_control_in_process.h"
#include "sonora/engine_control_server.h"
#include "sonora/engine_settings_store.h"
#include "sonora/record_folder.h"
#include "sonora/exit_watchdog.h"
#include "sonora/alsa_backend.h"
#include "sonora/fake_backend.h"
#include "sonora/jack_backend.h"
#include "sonora/machine_latency.h"
#include "sonora/multi_interface.h"
#include "sonora/output_names.h"
#include "sonora/platform/file.h"
#include "sonora/platform/ipc.h"
#include "sonora/platform/process.h"
#include "sonora/plugin_paths.h"
#include "sonora/platform/process_setup.h"
#include "sonora/rate_switch.h"
#include "sonora/session.h"
#include "sonora/session_commands.h"
#include "sonora/sync/ltc_channel_tap.h"
#include "sonora/settings_flags.h"
#include "sonora/switchable_backend.h"

namespace {

using sonora::backend::AudioBackend;

// --alsa-period and friends; read when the "alsa" backend is made.
sonora::AlsaBackend::Options g_alsa_options;

// The one place that names a concrete backend; everything below speaks
// AudioBackend. "fake" is drivers/fake on its own thread at real-time pace,
// shaped as the UMC1820, so the whole engine runs with no audio server;
// "fake:onboard" is a laptop's 2-input onboard audio instead. "alsa" is the
// card itself, no server (ADR-0053).
std::unique_ptr<AudioBackend> make_backend(const std::string& name) {
    if (name == "alsa") return std::make_unique<sonora::AlsaBackend>(g_alsa_options);
    // Only lists the interfaces' ports; MultiInterface runs the stream.
    if (name == "multi") return sonora::make_device_set_probe(sonora::device_set_options(g_alsa_options, 0));
    if (name == "jack") return std::make_unique<sonora::JackBackend>();
    if (name == "fake" || name == "fake:onboard") {
        sonora::FakeBackend::Config cfg = name == "fake"
                                              ? sonora::FakeBackend::Config{}
                                              : sonora::FakeBackend::onboard_config();
        cfg.mode = sonora::FakeBackend::Mode::Thread;
        return std::make_unique<sonora::FakeBackend>(cfg);
    }
    return nullptr;
}

// --measure-latency: the round trip from out_<output> to in_<input>, which
// the operator has cabled together, before anything records (ADR-0019 §4).
// Measured, it is the session's L (true); otherwise L stays as it was and
// the operator is told why. 1-based, as the ports are named.
bool measure_latency(sonora::Session& session, uint32_t output, uint32_t input) {
    sonora::LatencyProbe& probe = session.latency_probe();
    sonora::LatencyProbe::Settings settings;
    settings.output = output - 1;
    settings.input = input - 1;
    const uint32_t rate = session.config().sample_rate;
    const std::string which =
        "--measure-latency out_" + std::to_string(output) + " to in_" + std::to_string(input);
    std::string error;
    if (!probe.start(settings, &error)) {
        std::fprintf(stderr, "sonora: %s: %s\n", which.c_str(), error.c_str());
        return false;
    }
    // Two windows a ping, and three more for each restart it allows, then
    // two seconds for the server to start the periods.
    const uint64_t window = settings.window != 0 ? settings.window : rate / 4;
    const uint64_t frames = (2 * settings.pings + 3 * (settings.pings + 2)) * window;
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds(1000 * frames / std::max<uint32_t>(rate, 1) + 2000);
    sonora::LatencyProbe::Result result{};
    while (!probe.poll(result)) {
        if (std::chrono::steady_clock::now() > deadline) {
            probe.cancel();
            // The audio thread answers the cancel with a result; taking it
            // returns the probe to idle, or a later start() is refused.
            // Bounded: a server that runs no periods never answers.
            for (int i = 0; i < 100 && !probe.poll(result); ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            std::fprintf(stderr, "sonora: %s: no result; is the audio server running periods?\n",
                         which.c_str());
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    const std::string said = sonora::LatencyProbe::describe(result, rate);
    if (result.outcome != sonora::LatencyProbe::Outcome::Measured) {
        std::fprintf(stderr, "sonora: %s: %s.\n", which.c_str(), said.c_str());
        return false;
    }
    if (!session.set_input_latency(result.frames, &error)) {
        std::fprintf(stderr, "sonora: %s: %s: %s\n", which.c_str(), said.c_str(), error.c_str());
        return false;
    }
    std::fprintf(stderr, "sonora: %s: %s. Takes are compensated by it.\n", which.c_str(),
                 said.c_str());
    return true;
}

// Where L comes from at start (ADR-0019, update of 2026-10-26), the first
// that applies: --input-latency (manual, for this run only),
// --measure-latency (measured, and kept), what this machine kept for the
// device, rate and period, the server's own report (the fallback), else 0.
// With 0 and no source, the control server reads the report again until the
// outputs are connected and it gives a figure.
// Before the first take can start: L is fixed during one. False when
// --input-latency is refused.
bool choose_latency(sonora::Session& session, sonora::backend::AudioBackend& audio,
                    long input_latency, uint32_t probe_output, uint32_t probe_input,
                    bool latency_file_given, sonora::EngineControlServer::Options& control) {
    using sonora::api::LatencySource;
    // The period keys the file, and the server says it only once its
    // periods run.
    for (int i = 0; i < 100 && audio.buffer_frames() == 0 && !audio.fatal(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    control.latency_key.device = audio.capture_device();
    control.latency_key.rate = session.config().sample_rate;
    control.latency_key.period = audio.buffer_frames();
    if (!latency_file_given) {
        control.latency_file = sonora::machine_latency_file(sonora::platform::user_config_dir());
    }
    // Every output the backend registered is one the probe can play on; the
    // client asks for a pair past this count to get NoPort.
    control.latency_outputs = std::max({2u, probe_output, control.output_count});
    if (input_latency >= 0) {
        std::string why;
        if (!session.set_input_latency(
                static_cast<uint32_t>(std::min<long>(input_latency, 0xFFFFFFFFL)), &why)) {
            std::fprintf(stderr, "sonora: --input-latency: %s\n", why.c_str());
            return false;
        }
        control.latency_source = LatencySource::Manual;
        if (probe_output != 0) {
            std::fprintf(stderr, "sonora: --measure-latency: not run, --input-latency gives L\n");
        }
        return true;
    }
    if (probe_output != 0 && !audio.fatal() && measure_latency(session, probe_output, probe_input)) {
        control.latency_source = LatencySource::Measured;
        std::string why;
        if (!control.latency_file.empty() &&
            !sonora::save_machine_latency(control.latency_file, control.latency_key,
                                          {session.input_latency(), LatencySource::Measured},
                                          why)) {
            std::fprintf(stderr, "sonora: the round trip is not kept for the next start: %s\n",
                         why.c_str());
        }
        return true;
    }
    sonora::KeptLatency kept;
    if (sonora::load_machine_latency(control.latency_file, control.latency_key, kept) &&
        session.set_input_latency(kept.frames)) {
        control.latency_source = kept.source;
        std::fprintf(stderr, "sonora: round trip %u frames, %s on this machine for %s\n",
                     kept.frames, kept.source == LatencySource::Manual ? "set" : "measured",
                     control.latency_key.device.empty() ? "these ports"
                                                        : control.latency_key.device.c_str());
        return true;
    }
    const uint32_t reported = audio.reported_latency();
    if (reported != 0 && session.set_input_latency(reported)) {
        control.latency_source = LatencySource::Backend;
        std::fprintf(stderr,
                     "sonora: round trip %u frames, as the audio server reports it; the "
                     "converters' delay is not in it, so measure it with a cable\n",
                     reported);
        return true;
    }
    control.latency_source = LatencySource::None;
    return true;
}

// Process-wide setup a backend needs before any thread exists.
void prepare_backend(const std::string& name) {
    if (name == "jack") sonora::JackBackend::prepare_process();
}

// How long leaving may take once the take is closed. jack_deactivate() and
// jack_client_close() wait on the server, and a stalled one never answers.
constexpr unsigned kTeardownSeconds = 5;
constexpr const char* kTeardownHung =
    "sonora: the audio server did not let go within 5 seconds; exiting"
    " without it. The take was already closed.\n";

// Waits for the inputs to be connected. This is not a test accommodation:
// on the appliance the engine starts at boot, and a USB interface may not be
// enumerated yet, so the auto-connect is retried as the wait goes on rather
// than once at its end. A patch made by hand counts as well. Gives up early,
// with 0, once the backend has failed: nothing it connects will ever be read.
int wait_for_inputs(AudioBackend& audio, double seconds) {
    const int immediate = audio.connected_input_count();
    if (immediate > 0 || seconds <= 0.0) return immediate;

    std::printf("sonora: waiting up to %.0fs for inputs...\n", seconds);
    std::fflush(stdout);

    double waited = 0.0;
    int polls = 0;
    while (waited < seconds && !sonora::platform::quit_requested() && !audio.fatal()) {
        ::usleep(100000);
        waited += 0.1;
        // Every half second: it lists the server's ports each time.
        if (++polls % 5 == 0) audio.connect_inputs_in_order();
        if (audio.connected_input_count() > 0) {
            // Give the rest of the ports a moment to land, so a 16-channel
            // interface does not start a take with two channels connected.
            ::usleep(500000);
            audio.connect_inputs_in_order();
            return audio.connected_input_count();
        }
    }
    return 0;
}

// After choose_capture_device(): jack_connect() returns before every server
// reports the link, so the count is read again for up to two seconds.
int connect_and_settle(AudioBackend& audio) {
    audio.connect_inputs_in_order();
    for (int i = 0; i < 20 && audio.connected_input_count() == 0; ++i) {
        ::usleep(100000);
    }
    return audio.connected_input_count();
}

// The reply to `seq`, polling the engine as an interface would, for up to
// `seconds`. False if none came.
bool await_reply(sonora::InProcessEngine& engine, uint64_t seq, double seconds,
                 sonora::api::CommandReply& out) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    sonora::api::Inbox in;
    while (std::chrono::steady_clock::now() < end && !sonora::platform::quit_requested()) {
        engine.poll(in);
        for (const auto& r : in.replies) {
            if (r.seq == seq) {
                out = r;
                return true;
            }
        }
        in.clear();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return false;
}

sonora::api::CommandReply run_command(sonora::InProcessEngine& engine, const std::string& id,
                                      int32_t target, double seconds) {
    sonora::api::CommandRequest r;
    r.command = id;
    r.target = target;
    sonora::api::CommandReply reply;
    reply.result = sonora::DispatchResult::Failed;
    if (!await_reply(engine, engine.send(r), seconds, reply)) {
        reply.result = sonora::DispatchResult::Failed;
        reply.message = "no reply within " + std::to_string(static_cast<int>(seconds)) + " s";
    }
    return reply;
}

// Records for a fixed duration and reports the result in one machine-readable
// line. Return code is the test verdict: anything non-zero means the recording
// is not trustworthy, even if files were produced.
//
// Driven through the control server with no socket, as an interface would
// drive it (ADR-0009, update "playback on the M4/M7 control server", item
// 5): arming, the take behind the residency gate, and the stop, so what is
// heard during the take is what --place put in the server's document.
int run_headless(sonora::Session& session, AudioBackend& audio, sonora::InProcessEngine& engine,
                 double seconds, int connected, const std::string& device, bool arm_all,
                 const std::vector<int>& arm_tracks) {
    // Before the take opens: a server lost while waiting would otherwise
    // leave a set of 0-frame files behind it.
    if (audio.fatal()) {
        std::fprintf(stderr, "sonora: not recording: %s.\n",
                     audio.fatal_reason().c_str());
        return 1;
    }
    if (connected == 0) {
        std::fprintf(stderr,
                     "sonora: refusing to record with no connected inputs;"
                     " the result would be silence: %s.\n",
                     sonora::why_no_inputs(audio, device, session.tracks().size())
                         .c_str());
        return 1;
    }

    std::string why;
    if (!engine.connect(why)) {
        std::fprintf(stderr, "sonora: the control server did not start: %s\n", why.c_str());
        return 1;
    }
    // Commands are answered in milliseconds; a take waits for its window
    // to be resident, a few seconds at worst on a slow disk.
    constexpr double kReplySeconds = 5.0;
    constexpr double kTakeSeconds = 15.0;
    if (arm_all) {
        const auto r = run_command(engine, "track.arm_all", -1, kReplySeconds);
        if (r.result != sonora::DispatchResult::Ok) {
            std::fprintf(stderr, "sonora: cannot arm: %s\n", r.message.c_str());
            return 1;
        }
    } else {
        for (const int t : arm_tracks) {
            if (session.tracks()[static_cast<std::size_t>(t)]->rec_armed()) continue;
            const auto r = run_command(engine, "track.toggle_arm", t, kReplySeconds);
            if (r.result != sonora::DispatchResult::Ok) {
                std::fprintf(stderr, "sonora: cannot arm track %d: %s\n", t + 1,
                             r.message.c_str());
                return 1;
            }
        }
    }

    // Never take 1 unconditionally: the server numbers the take from the
    // folder, so a run against a session that already holds takes adds one.
    // The reply comes once the take has started, or with why it did not.
    const auto rec = run_command(engine, "transport.record", -1, kTakeSeconds);
    if (rec.result != sonora::DispatchResult::Ok) {
        std::fprintf(stderr, "sonora: cannot record: %s\n", rec.message.c_str());
        return 1;
    }
    // The take starts at the playhead, which stands still until it does.
    const uint64_t origin = session.transport().playhead();

    const uint64_t target =
        static_cast<uint64_t>(seconds * session.transport().sample_rate());

    // Wall-clock bound as well as a sample bound: if the server stops calling
    // the callback the playhead stops advancing, and waiting on samples alone
    // would hang forever instead of failing.
    const double deadline = seconds * 2.0 + 5.0;
    double waited = 0.0;

    const auto abandon = [&session, &engine]() {
        engine.shutdown();
        session.stop();
    };
    while (!sonora::platform::quit_requested() &&
           session.transport().playhead() - origin < target) {
        // Server loss, or a rate or buffer size change: the backend has
        // stopped feeding the session, so close the take and say why.
        if (audio.fatal()) {
            std::fprintf(stderr, "sonora: %s.\n", audio.fatal_reason().c_str());
            abandon();
            return 1;
        }
        ::usleep(20000);
        waited += 0.02;
        if (waited > deadline) {
            std::fprintf(stderr,
                         "sonora: timed out after %.1fs with %llu of %llu"
                         " frames captured.\n",
                         waited,
                         static_cast<unsigned long long>(
                             session.transport().playhead() - origin),
                         static_cast<unsigned long long>(target));
            abandon();
            return 1;
        }
    }

    const auto stop = run_command(engine, "transport.stop", -1, kTakeSeconds);
    engine.shutdown();
    if (stop.result != sonora::DispatchResult::Ok) {
        std::fprintf(stderr, "sonora: %s\n", stop.message.c_str());
        session.stop();
        return 1;
    }

    // Read the counters after the stop, so the disk thread has flushed and
    // the overrun total is final rather than a snapshot mid-drain.
    const uint32_t xruns = audio.xruns();
    const uint32_t steps = audio.clock_discontinuities();
    const uint32_t overruns = session.disk().total_overruns();

    uint64_t frames_on_disk = 0;
    int files = 0;
    for (const auto& tr : session.tracks()) {
        if (tr->writer().frames_written() == 0) continue;
        ++files;
        if (frames_on_disk == 0) {
            frames_on_disk = tr->writer().frames_written();
        } else if (tr->writer().frames_written() != frames_on_disk) {
            // Tracks drifting apart means the capture is unusable even though
            // every individual file is well-formed.
            std::fprintf(stderr,
                         "sonora: tracks disagree on length (%llu vs %llu).\n",
                         static_cast<unsigned long long>(frames_on_disk),
                         static_cast<unsigned long long>(
                             tr->writer().frames_written()));
            return 1;
        }
    }

    // A clock step puts no hole in the audio, so it is reported rather than
    // failed: the take's timestamps after it do not follow on from before.
    // A playback miss is a hole in what was heard during the take.
    // checkpoint_ms is the longest the rings waited on one take's sync, the
    // figure the ring's depth must cover (session-format.md, "Crash
    // recovery"); last, so the fields before it parse as they always have.
    const uint64_t misses = session.playback_misses();
    const uint64_t dropped = session.dropped_samples();
    std::printf("RESULT files=%d connected=%d frames=%llu requested=%llu"
                " rate=%u buffer=%u xruns=%u clock_steps=%u overruns=%u misses=%llu"
                " dropped=%llu checkpoints=%u checkpoint_ms=%.1f\n",
                files, connected,
                static_cast<unsigned long long>(frames_on_disk),
                static_cast<unsigned long long>(target),
                audio.sample_rate(), audio.buffer_frames(), xruns, steps, overruns,
                static_cast<unsigned long long>(misses),
                static_cast<unsigned long long>(dropped),
                static_cast<unsigned>(session.disk().checkpoints()),
                static_cast<double>(session.disk().longest_checkpoint_ns()) / 1e6);

    if (files == 0) {
        std::fprintf(stderr, "sonora: no audio was written.\n");
        return 1;
    }
    if (misses > 0) {
        std::fprintf(stderr,
                     "sonora: %llu playback chunks were not resident when played.\n",
                     static_cast<unsigned long long>(misses));
        return 1;
    }
    if (dropped > 0) {
        std::fprintf(stderr,
                     "sonora: %llu recorded samples reached no file; the audio"
                     " callback outlasted the stop.\n",
                     static_cast<unsigned long long>(dropped));
        return 1;
    }
    if (xruns > 0 || overruns > 0) {
        std::fprintf(stderr,
                     "sonora: %u xruns and %u overruns; the recording has"
                     " holes in it.\n", xruns, overruns);
        return 1;
    }
    if (frames_on_disk < target) {
        std::fprintf(stderr,
                     "sonora: short by %llu frames.\n",
                     static_cast<unsigned long long>(target - frames_on_disk));
        return 1;
    }
    return 0;
}

// The open's refusal of a server at another rate (JackBackend::open()).
bool rate_refusal(const std::string& error) {
    return error.find("server runs at") != std::string::npos;
}

struct SilentCallback final : sonora::backend::ProcessCallback {
    void process(const sonora::backend::AudioBlock&) noexcept override {}
};

// Whether the server's graph runs at `rate`, as a new client of it sees it:
// a client that opens and is closed again, never activated. A refusal other
// than the rate's (no device chosen, the server gone) does not say no.
bool graph_runs_at(const std::string& backend_name, uint32_t rate) {
    const std::unique_ptr<AudioBackend> probe = make_backend(backend_name);
    if (!probe) return true;
    SilentCallback silent;
    std::string error;
    if (probe->open({"sonora-rate-probe", 0, 0, rate, std::string()}, silent, error)) {
        probe->deactivate();
        return true;
    }
    return !rate_refusal(error);
}

}  // namespace

// main() at the end: a rate switch returns from here with every object made
// here gone (the folder lock, the socket, the backend) before it execs.
static int run_engine(int argc, char** argv, uint32_t& restart_rate, bool& restart_forced) {
    sonora::SessionConfig cfg;
    cfg.track_loudness = true;   // the strips' loudness readouts (N1 meters)
    // ADR-0018 §3: without --dir the engine starts a new session, in a
    // fresh Untitled folder under the sessions root (~/Sessions, on the
    // machine's own disk on an installed system), and makes another for
    // every new session after it.
    std::string sessions_root;
    bool dir_given = false;
    bool tracks_given = false;

    // Headless operation exists so the engine can be tested without a human
    // at a keyboard. Booting a machine to find out whether a change records
    // is too slow to iterate on.
    double record_seconds = 0.0;  // 0 means interactive
    double wait_for_inputs_seconds = 0.0;
    bool arm_all = false;
    // ADR-0271: the engine is sized for max_tracks; --tracks is what a new
    // document starts with.
    bool tracks_auto = false;
    int max_tracks = 128;
    constexpr int kDefaultTracks = 8;
    constexpr int kTrackCeiling = 1024;
    // Tracks armed one by one, 0-based; and what --place puts on track 1, 2...
    std::vector<int> arm_tracks;
    std::vector<std::string> place_files;
    bool no_input_monitoring = false;
    // ADR-0019 §4: L given, and the cabled pair to measure it on (0: none).
    long input_latency = -1;
    uint32_t probe_output = 0;
    uint32_t probe_input = 0;
    // The outputs registered, out_1..out_N: the UMC1820's ten, so output
    // paths (ADR-0060) have pairs to play on.
    uint32_t output_ports = 10;
    std::string keymap_path;
    std::string capture_device;
    std::string backend_name = "jack";
    std::string control_socket;
    std::string tui_path;
    bool headless = false;
    bool lock = true;
    sonora::EngineControlServer::Options control;
    // session-format.md, "Autosave": every 60 s while there are edits.
    control.autosave_period_ms = 60000;
    bool plugin_cache_given = false;
    bool plugin_block_list_given = false;
    bool latency_file_given = false;
    // The Preferences file (ADR-0204): a flag given for a run wins over it.
    std::string settings_file;
    bool settings_file_given = false;
    bool autosave_given = false;
    bool automatch_given = false;
    bool alsa_period_given = false;
    bool backups_given = false;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--dir") == 0 && i + 1 < argc) {
            cfg.dir = argv[++i];
            dir_given = true;
        } else if (std::strcmp(argv[i], "--sessions") == 0 && i + 1 < argc) {
            sessions_root = argv[++i];
        } else if (std::strcmp(argv[i], "--tracks") == 0 && i + 1 < argc) {
            ++i;
            tracks_given = true;
            if (std::strcmp(argv[i], "auto") == 0) {
                tracks_auto = true;  // resolved below, once we can ask
            } else {
                tracks_auto = false;
                cfg.initial_tracks = std::atoi(argv[i]);
            }
        } else if (std::strcmp(argv[i], "--max-tracks") == 0 && i + 1 < argc) {
            max_tracks = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--rate") == 0 && i + 1 < argc) {
            cfg.sample_rate = static_cast<uint32_t>(std::atoi(argv[++i]));
        } else if (std::strcmp(argv[i], "--float") == 0) {
            cfg.format = sonora::WavWriter::Format::Float32;
        } else if (std::strcmp(argv[i], "--record") == 0 && i + 1 < argc) {
            record_seconds = std::atof(argv[++i]);
        } else if (std::strcmp(argv[i], "--wait-for-inputs") == 0 &&
                   i + 1 < argc) {
            wait_for_inputs_seconds = std::atof(argv[++i]);
        } else if (std::strcmp(argv[i], "--arm-all") == 0) {
            arm_all = true;
        } else if (std::strcmp(argv[i], "--arm") == 0 && i + 1 < argc) {
            const int n = std::atoi(argv[++i]);
            if (n < 1) {
                std::fprintf(stderr, "sonora: --arm takes a track number from 1\n");
                return 2;
            }
            if (std::find(arm_tracks.begin(), arm_tracks.end(), n - 1) == arm_tracks.end()) {
                arm_tracks.push_back(n - 1);
            }
        } else if (std::strcmp(argv[i], "--place") == 0 && i + 1 < argc) {
            place_files.emplace_back(argv[++i]);
        } else if (std::strcmp(argv[i], "--no-input-monitoring") == 0) {
            no_input_monitoring = true;
        } else if (std::strcmp(argv[i], "--input-latency") == 0 && i + 1 < argc) {
            input_latency = std::atol(argv[++i]);
            if (input_latency < 0) {
                std::fprintf(stderr, "sonora: --input-latency takes a frame count from 0\n");
                return 2;
            }
        } else if (std::strcmp(argv[i], "--measure-latency") == 0 && i + 1 < argc) {
            unsigned out = 0, in = 0;
            char rest = 0;
            if (std::sscanf(argv[++i], "%u:%u%c", &out, &in, &rest) != 2 || out == 0 || in == 0) {
                std::fprintf(stderr, "sonora: --measure-latency takes OUT:IN, port numbers from 1\n");
                return 2;
            }
            probe_output = out;
            probe_input = in;
        } else if (std::strcmp(argv[i], "--outputs") == 0 && i + 1 < argc) {
            const long n = std::atol(argv[++i]);
            if (n < 2 || n > 64) {
                std::fprintf(stderr, "sonora: --outputs takes a count from 2 to 64\n");
                return 2;
            }
            output_ports = static_cast<uint32_t>(n);
        } else if (std::strcmp(argv[i], "--plugin-host") == 0 && i + 1 < argc) {
            control.plugin_host = argv[++i];
        } else if (std::strcmp(argv[i], "--plugin-bundle") == 0 && i + 1 < argc) {
            control.plugin_bundles.emplace_back(argv[++i]);
        } else if (std::strcmp(argv[i], "--plugin-cache") == 0 && i + 1 < argc) {
            control.plugin_cache = argv[++i];
            plugin_cache_given = true;
        } else if (std::strcmp(argv[i], "--plugin-block-list") == 0 && i + 1 < argc) {
            control.plugin_block_list = argv[++i];
            plugin_block_list_given = true;
        } else if (std::strcmp(argv[i], "--latency-file") == 0 && i + 1 < argc) {
            control.latency_file = argv[++i];
            latency_file_given = true;
        } else if (std::strcmp(argv[i], "--keymap") == 0 && i + 1 < argc) {
            keymap_path = argv[++i];
        } else if (std::strcmp(argv[i], "--device") == 0 && i + 1 < argc) {
            capture_device = argv[++i];
        } else if (std::strcmp(argv[i], "--backend") == 0 && i + 1 < argc) {
            backend_name = argv[++i];
        } else if (std::strcmp(argv[i], "--control-socket") == 0 && i + 1 < argc) {
            control_socket = argv[++i];
        } else if (std::strcmp(argv[i], "--headless") == 0) {
            headless = true;
        } else if (std::strcmp(argv[i], "--tui") == 0 && i + 1 < argc) {
            tui_path = argv[++i];
        } else if (std::strcmp(argv[i], "--no-memlock") == 0) {
            lock = false;
        } else if (std::strcmp(argv[i], "--midi-max-entries") == 0 && i + 1 < argc) {
            const long long n = std::atoll(argv[++i]);
            if (n < 1) {
                std::fprintf(stderr, "sonora: --midi-max-entries takes a count from 1\n");
                return 2;
            }
            control.midi_max_entries = static_cast<uint64_t>(n);
        } else if (std::strcmp(argv[i], "--autosave-seconds") == 0 && i + 1 < argc) {
            char* end = nullptr;
            const long long n = std::strtoll(argv[++i], &end, 10);
            if (end == argv[i] || *end != '\0' || n < 0 || n > 86400) {
                std::fprintf(stderr, "sonora: --autosave-seconds takes 0 (off) to 86400\n");
                return 2;
            }
            control.autosave_period_ms = static_cast<uint64_t>(n) * 1000;
            autosave_given = true;
        } else if (std::strcmp(argv[i], "--automatch-ms") == 0 && i + 1 < argc) {
            char* end = nullptr;
            const long long n = std::strtoll(argv[++i], &end, 10);
            if (end == argv[i] || *end != '\0' ||
                n < static_cast<long long>(sonora::SessionConfig::kMinTouchReturnMs) ||
                n > static_cast<long long>(sonora::SessionConfig::kMaxTouchReturnMs)) {
                std::fprintf(stderr, "sonora: --automatch-ms takes 10 to 5000\n");
                return 2;
            }
            cfg.touch_return_ms = static_cast<uint32_t>(n);
            automatch_given = true;
        } else if (std::strcmp(argv[i], "--alsa-period") == 0 && i + 1 < argc) {
            char* end = nullptr;
            const long long n = std::strtoll(argv[++i], &end, 10);
            if (end == argv[i] || *end != '\0' || n < 16 || n > 8192) {
                std::fprintf(stderr, "sonora: --alsa-period takes 16 to 8192 frames\n");
                return 2;
            }
            g_alsa_options.period_frames = static_cast<uint32_t>(n);
            alsa_period_given = true;
        } else if (std::strcmp(argv[i], "--alsa-periods") == 0 && i + 1 < argc) {
            char* end = nullptr;
            const long long n = std::strtoll(argv[++i], &end, 10);
            if (end == argv[i] || *end != '\0' || n < 2 || n > 8) {
                std::fprintf(stderr, "sonora: --alsa-periods takes 2 to 8\n");
                return 2;
            }
            g_alsa_options.periods = static_cast<uint32_t>(n);
        } else if (std::strcmp(argv[i], "--alsa-rtprio") == 0 && i + 1 < argc) {
            char* end = nullptr;
            const long long n = std::strtoll(argv[++i], &end, 10);
            if (end == argv[i] || *end != '\0' || n < 0 || n > 99) {
                std::fprintf(stderr, "sonora: --alsa-rtprio takes 0 (off) to 99\n");
                return 2;
            }
            g_alsa_options.rt_priority = static_cast<int>(n);
        } else if (std::strcmp(argv[i], "--backups") == 0 && i + 1 < argc) {
            char* end = nullptr;
            const long long n = std::strtoll(argv[++i], &end, 10);
            if (end == argv[i] || *end != '\0' || n < 0 || n > 1000) {
                std::fprintf(stderr, "sonora: --backups takes a count from 0 to 1000\n");
                return 2;
            }
            control.backups = static_cast<std::size_t>(n);
            backups_given = true;
        } else if (std::strcmp(argv[i], "--settings-file") == 0 && i + 1 < argc) {
            settings_file = argv[++i];
            settings_file_given = true;
        } else if (std::strcmp(argv[i], "--announce-versions") == 0 && i + 2 < argc) {
            control.protocol_version = static_cast<uint32_t>(std::atoi(argv[++i]));
            control.state_layout_version = static_cast<uint32_t>(std::atoi(argv[++i]));
        } else if (std::strcmp(argv[i], "--help") == 0) {
            std::printf(
                "usage: sonora-engine [options]\n"
                "  --dir PATH        start in this session folder; a new session\n"
                "                    opened later stays in it unless --sessions\n"
                "                    is given too\n"
                "  --sessions ROOT   where new sessions get their own Untitled\n"
                "                    folder (default ~/Sessions); without --dir\n"
                "                    the engine starts in a fresh one\n"
                "  --tracks N|auto   start with N tracks, or one per capture channel.\n"
                "                    Without it a new session has no tracks (Master\n"
                "                    only); record slots are still one per channel\n"
                "  --max-tracks N    tracks the engine can play and record, sized\n"
                "                    at start (default 128)\n"
                "  --device NAME     capture device to record from. Without it,\n"
                "                    the first line of ~/.config/sonora/device or\n"
                "                    /etc/sonora/device; without those, the one USB\n"
                "                    audio interface or, once the wait is over with\n"
                "                    none, the one onboard device\n"
                "  --backend NAME    jack (default), or fake: no audio server, an\n"
                "                    18-in UMC1820 with a distinct tone per channel\n"
                "                    (fake:onboard: 2-in onboard audio instead), or\n"
                "                    alsa: the card directly, no server, nothing else\n"
                "                    may hold it (--device names the card by id), or\n"
                "                    multi: every USB interface at once, up to 8, on\n"
                "                    ALSA as one clock (Interface 1 the master)\n"
                "  --alsa-period N   alsa: frames per period (default 128)\n"
                "  --alsa-periods N  alsa: periods in the ring (default 2)\n"
                "  --alsa-rtprio N   alsa: SCHED_FIFO priority (default 70, 0: off)\n"
                "  --rate HZ         session sample rate (default 48000)\n"
                "  --float           record 32-bit float instead of 24-bit\n"
                "  --arm-all         arm every track at startup\n"
                "  --arm N           arm track N at startup (repeatable)\n"
                "  --place FILE      play FILE (relative to --dir) on track 1, at\n"
                "                    its BWF time reference (repeatable: tracks 2, 3...)\n"
                "  --no-input-monitoring\n"
                "                    armed tracks send nothing to the monitor bus\n"
                "  --input-latency FRAMES\n"
                "                    the round trip out and back in; takes are placed\n"
                "                    that much earlier (default 0)\n"
                "  --measure-latency OUT:IN\n"
                "                    measure it on out_OUT, cabled to in_IN, at start\n"
                "                    (impulses at -20 dBFS on out_OUT), and keep it for\n"
                "                    this device, rate and period; without either, L is\n"
                "                    what was kept, else what the audio server reports\n"
                "  --outputs N         register out_1..out_N (default 10), the pairs the\n"
                "                      Master and the output paths play on\n"
                "  --plugin-host PATH  the plugin host (default: sonora-plugin-host\n"
                "                    beside this binary; none: inserts show faulted)\n"
                "  --plugin-bundle DIR  an extra LV2/VST3 bundle directory (repeatable)\n"
                "  --plugin-cache PATH  the plugin catalog cache (default:\n"
                "                    ~/.cache/sonora/plugin-catalog.json; \"\": in memory)\n"
                "  --plugin-block-list PATH  the plug-ins the operator blocked (default:\n"
                "                    ~/.config/sonora/plugin-blocklist.json; \"\": in memory)\n"
                "  --latency-file PATH  where the round trip is kept per device, rate\n"
                "                    and period (default: ~/.config/sonora/latency.conf;\n"
                "                    \"\": neither read nor kept)\n"
                "  --keymap PATH     key map for the terminal interface\n"
                "  --midi-max-entries N\n"
                "                    MIDI notes and events a session may hold, undo\n"
                "                    history included (default 16777216); a session\n"
                "                    over it opens only once this is raised\n"
                "  --autosave-seconds S\n"
                "                    autosave a session that has a file this often\n"
                "                    while it has edits, and after each take\n"
                "                    (default 60; 0: never)\n"
                "  --automatch-ms MS how long a released Touch fader or pan glides\n"
                "                    back to its lane or static value (AutoMatch;\n"
                "                    default 250, 10 to 5000)\n"
                "  --backups N       earlier session files each save keeps in\n"
                "                    \"Session File Backups\" (default 20; 0: none)\n"
                "  --settings-file PATH  the Preferences values: autosave, backups,\n"
                "                    AutoMatch, device, buffer (alsa's period)\n"
                "                    (default: ~/.config/sonora/engine-settings.conf;\n"
                "                    \"\": the defaults, kept in memory). A value out\n"
                "                    of range refuses the start; a flag wins for a run\n"
                "  --record SECONDS  record for SECONDS, then exit (headless)\n"
                "  --wait-for-inputs SECONDS\n"
                "                    wait for a capture connection, or a USB\n"
                "                    interface, before recording (default 0: start at\n"
                "                    once; with no device ready the engine starts\n"
                "                    without one, says so, and opens it once it comes\n"
                "                    or is picked in Preferences)\n"
                "  --control-socket PATH\n"
                "                    where interfaces connect (default\n"
                "                    $XDG_RUNTIME_DIR/sonora/engine.sock)\n"
                "  --headless        start no terminal interface, even on a tty\n"
                "  --tui PATH        the terminal interface to start (default:\n"
                "                    sonora-tui beside this program)\n"
                "  --no-memlock      development only: run without locked memory;\n"
                "                    the audio thread may page-fault (xruns)\n"
                "  --announce-versions PROTOCOL LAYOUT\n"
                "                    announce other versions in Hello, for the\n"
                "                    conformance suite's mismatch check\n");
            return 0;
        } else {
            std::fprintf(stderr, "sonora: unknown option %s\n", argv[i]);
            return 2;
        }
    }

    // Before anything else is set up: a misspelled backend is a usage error.
    if (!make_backend(backend_name)) {
        std::fprintf(stderr, "sonora: unknown backend %s (jack, alsa, multi, fake, fake:onboard)\n",
                     backend_name.c_str());
        return 2;
    }

    if (record_seconds > 0.0 && !arm_all && arm_tracks.empty()) {
        // Recording nothing for ten seconds and exiting 0 is a test that
        // passes while proving nothing. Refuse it.
        std::fprintf(stderr,
                     "sonora: --record needs at least one armed track;"
                     " pass --arm-all or --arm N.\n");
        return 2;
    }

    // Before the device is chosen and the session sized: both take from it.
    if (!settings_file_given) {
        settings_file = sonora::engine_settings_file(sonora::platform::user_config_dir());
    }
    sonora::api::EngineSettings stored;
    {
        std::string why;
        if (!sonora::load_engine_settings(settings_file, stored, why)) {
            std::fprintf(stderr,
                         "sonora: %s. Refusing to start: correct the value or remove the"
                         " file to start from the defaults.\n",
                         why.c_str());
            return 2;
        }
    }
    sonora::RunSettings run{control.autosave_period_ms, control.backups, cfg.touch_return_ms,
                            capture_device, g_alsa_options.period_frames};
    const sonora::api::EngineSettings running = sonora::take_settings(
        stored,
        {autosave_given, backups_given, automatch_given, !capture_device.empty(), alsa_period_given},
        run);
    control.autosave_period_ms = run.autosave_period_ms;
    control.backups = run.backups;
    cfg.touch_return_ms = run.automatch_ms;
    g_alsa_options.period_frames = run.alsa_period_frames;
    if (capture_device.empty() && !run.device.empty()) {
        capture_device = run.device;
        std::printf("sonora: capture device \"%s\", from %s\n", capture_device.c_str(),
                    settings_file.c_str());
    }
    // Outlives the control server, which answers EngineSettingsSet with it.
    sonora::EngineSettingsFile settings_store(settings_file, stored, running);
    control.settings = &settings_store;

    // The appliance's unit passes no --device, so a choice that has to
    // survive a reboot lives in a file the operator can edit instead.
    if (capture_device.empty()) {
        std::string from;
        capture_device = sonora::read_device_setting(
            sonora::device_setting_paths(std::getenv("HOME"), "/etc/sonora"), &from);
        if (!capture_device.empty()) {
            std::printf("sonora: capture device \"%s\", from %s\n",
                        capture_device.c_str(), from.c_str());
        }
    }
    // Named, the device is never replaced by the default policy's choice.
    const bool device_named = !capture_device.empty();
    // Set when the default fell back to a non-USB device, for the screen.
    std::string onboard_notice;

    // First, while this is the only thread: it may set the environment.
    prepare_backend(backend_name);

    // Before anything that waits: wait_for_inputs() can sit for a minute at
    // boot, and a SIGTERM or hangup in that time must still end in a clean
    // stop. The keyboard raises none of these -- the key reading mode turns
    // ISIG off, because Ctrl+C is edit.copy in a profile -- unless the
    // profile cannot quit; see keep_interrupt_key().
    sonora::platform::install_quit_handlers();

    // Before anything touches hardware: a second engine on the same socket
    // is refused while it can still leave without having opened a device.
    // The headless --record mode has no interface and no socket.
    std::unique_ptr<sonora::platform::ControlListener> listener;
    if (record_seconds <= 0.0) {
        if (control_socket.empty()) control_socket = sonora::platform::default_control_endpoint();
        std::string err;
        listener = sonora::platform::ControlListener::listen(control_socket, err);
        if (!listener) {
            std::fprintf(stderr, "sonora: cannot open the control socket: %s\n", err.c_str());
            return 1;
        }
    }

    // Before the session's rings and before any JACK client and its threads
    // exist, so all of them are locked as they are mapped. Refused rather
    // than warned about: on the appliance the unit grants unlimited memlock,
    // so a failure means the image is wrong, and a page fault on the audio
    // thread shows up only as xruns nobody can explain. --no-memlock is for
    // a developer's machine (WSL's default limit is 64 KiB), and says so.
    if (!lock) {
        std::fprintf(stderr,
                     "sonora: --no-memlock: memory is not locked; the audio thread may"
                     " page-fault and drop out. Never on the appliance.\n");
    } else {
        std::string why;
        if (!sonora::platform::lock_memory(why)) {
            std::fprintf(stderr,
                         "sonora: cannot lock memory: %s. Refusing to start:"
                         " the audio thread could page-fault mid-take.\n",
                         why.c_str());
            return 1;
        }
    }

    if (max_tracks < 1 || max_tracks > kTrackCeiling || cfg.initial_tracks < 0 ||
        cfg.initial_tracks > kTrackCeiling) {
        std::fprintf(stderr, "sonora: --tracks and --max-tracks take 1 to %d\n", kTrackCeiling);
        return 2;
    }
    if (!tracks_auto && cfg.initial_tracks == 0) cfg.initial_tracks = kDefaultTracks;
    double wait_left = wait_for_inputs_seconds;
    if (tracks_auto) {
        // One track per capture channel of the device recorded from. Guessing
        // a number means either silent tracks or inputs nobody is recording.
        // The session is sized before it exists, so the startup wait for a
        // late interface, and the fallback after it, happen here. Only the
        // chosen device counts: onboard audio's two ports are not channels
        // of the interface, nor the interface's eighteen of onboard audio.
        // A backend of its own, gone before the session's is opened.
        const std::unique_ptr<AudioBackend> probe = make_backend(backend_name);
        std::vector<sonora::backend::PortInfo> all, ports;
        std::string why;
        bool said = false;
        for (double waited = 0.0;; waited += 0.5) {
            const bool over = waited >= wait_for_inputs_seconds || sonora::platform::quit_requested();
            all = probe->physical_capture_ports();
            if (!sonora::backend::select_device(all, capture_device, ports, why, over)) {
                std::fprintf(stderr, "sonora: --tracks auto: %s\n", why.c_str());
                if (record_seconds > 0.0) return 1;
                ports.clear();
                break;
            }
            if (!ports.empty() || over) {
                wait_left = std::max(0.0, wait_for_inputs_seconds - waited);
                break;
            }
            if (!said) {
                std::printf("sonora: waiting up to %.0fs for %s...\n",
                            wait_for_inputs_seconds,
                            device_named ? capture_device.c_str() : "a USB interface");
                std::fflush(stdout);
                said = true;
            }
            ::usleep(500000);
        }
        const int channels = static_cast<int>(ports.size());
        if (channels == 0) {
            std::fprintf(stderr, "sonora: --tracks auto found no capture channels: %s.\n",
                         sonora::backend::describe_absent(all, capture_device).c_str());
            // Interactive starts anyway, at the default track count, and the
            // operator picks a device (ADR-0248).
            if (record_seconds > 0.0) return 1;
            cfg.initial_tracks = kDefaultTracks;
        } else {
            cfg.initial_tracks = channels;
            // Pinned by name, so a second card appearing before open() cannot
            // change the device the session was sized to.
            capture_device = ports.front().device;
            if (!device_named && !ports.front().usb) {
                onboard_notice = sonora::onboard_notice(capture_device);
                std::fprintf(stderr, "sonora: %s\n", onboard_notice.c_str());
            }
            std::printf("sonora: %d capture channels detected on %s\n", channels,
                        capture_device.c_str());
        }
    }
    // Every capture channel is an input any track can record, up to the
    // capacity: the backend registers that many, past the device's are
    // silence (ADR-0271).
    cfg.track_count = std::max(max_tracks, cfg.initial_tracks);

    // --dir and the tests keep the folder they name for every session;
    // --sessions, or neither, gives each new session its own: in the
    // Preferences record folder when one is set and --sessions is not given
    // (a flag wins for its run), else in the sessions folder.
    // An unusable record folder is said as a Notice once the server runs,
    // and reported as not in use (kSettingsPendingRecordFolder).
    std::string record_folder_notice;
    const bool sessions_given = !sessions_root.empty();
    if (!dir_given && !sessions_given) {
        sessions_root = sonora::platform::default_session_root(std::getenv("HOME"));
    }
    settings_store.use_record_folder({}, dir_given || sessions_given);
    if (!dir_given) {
        const std::string start_root = sonora::start_session_root(
            sessions_given ? std::string() : stored.record_folder, sessions_root,
            record_folder_notice);
        if (start_root != sessions_root) control.record_folder = start_root;
        settings_store.use_record_folder(control.record_folder, sessions_given);
        if (!record_folder_notice.empty()) {
            std::fprintf(stderr, "sonora: %s\n", record_folder_notice.c_str());
        }
        // An earlier engine that died left empty ones behind; they would
        // push this session's name on to "Untitled 2".
        sonora::ActiveFolder::remove_empty_untitled(start_root);
        std::string why;
        cfg.dir = sonora::ActiveFolder::make_untitled(start_root, why, start_root == sessions_root);
        if (cfg.dir.empty()) {
            std::fprintf(stderr, "sonora: %s\n", why.c_str());
            return 1;
        }
    }
    control.sessions_root = sessions_root;

    sonora::Session session(cfg);
    // Locked before recovery: a second engine on the folder would treat the
    // first one's open takes as unfinished and cut the frame being written.
    // The lock is held until the process exits or another folder is
    // entered. The control socket does not cover this: --record opens
    // none, and --socket can name another. Recovery runs before anything
    // records: a take an earlier engine died recording (kill -9, a crash,
    // power) gets the length that reached the disk.
    sonora::ActiveFolder active_folder;
    std::vector<std::string> recovered;
    {
        std::string why;
        const sonora::ActiveFolder::Kind kind =
            dir_given ? sonora::ActiveFolder::Kind::Named : sonora::ActiveFolder::Kind::Untitled;
        if (!active_folder.enter(session, cfg.dir, kind, why, recovered)) {
            std::fprintf(stderr, "sonora: %s\n", why.c_str());
            if (!dir_given) {
                std::error_code ec;
                std::filesystem::remove(std::filesystem::path(cfg.dir) / "Audio Files", ec);
                std::filesystem::remove(cfg.dir, ec);
            }
            return 1;
        }
    }
    for (const std::string& line : recovered) {
        std::fprintf(stderr, "sonora: %s\n", line.c_str());
    }

    // LTC sync's audio-thread tap (ADR-0124 amendment of 2026-11-15): the
    // backend calls the session, then the tap, which copies the chased
    // input and plays the generated output. A second of ring each way; the
    // output waits for 50 ms queued so a control tick's gap is no dropout.
    // Off until sync.ltc.set; declared before the backend, which it outlives.
    sonora::sync::LtcChannelTap ltc_tap(cfg.sample_rate, cfg.sample_rate / 20);
    sonora::sync::LtcTapCallback callback(session, ltc_tap);
    // Declared after the session, so it is destroyed first: its destructor
    // deactivates, and the callback never outlives what it calls into.
    // The one backend the engine keeps; the stream moves between real ones
    // under it when the operator picks another device (ADR-0248).
    // --backend multi (ADR-0289): outlives `audio`, which drives its host.
    const std::unique_ptr<sonora::MultiInterface> multi =
        backend_name == "multi" ? std::make_unique<sonora::MultiInterface>(
                                      session, sonora::device_set_options(g_alsa_options, cfg.sample_rate))
                                : nullptr;
    const auto audio = std::make_unique<sonora::SwitchableBackend>([backend_name, &multi]() {
        return multi ? multi->backend() : make_backend(backend_name);
    });
    std::string backend_error;
    // Destroyed before `audio`, so every way out from here bounds the
    // backend's teardown; the explicit deactivate() calls below arm it first
    // themselves.
    struct BoundedTeardown {
        ~BoundedTeardown() { sonora::arm_exit_watchdog(kTeardownSeconds, kTeardownHung); }
    } const bounded_teardown;
    // open() refuses a server at any rate but the session's, since a
    // mismatch would write wrong-pitch files, and refuses to guess between
    // two USB interfaces.
    // Two outputs: the fixed stereo monitor bus (ADR-0009 §4.6), and as far
    // as the latency probe's if it is past them.
    if (probe_input > static_cast<uint32_t>(cfg.track_count)) {
        std::fprintf(stderr, "sonora: --measure-latency: there is no in_%u with %d tracks\n",
                     probe_input, cfg.track_count);
        return 2;
    }
    // engine.rate.switch (ADR-0270). Only a JACK client runs on a server
    // whose rate the engine moves; ALSA opens the card at the rate it is
    // started with, and the restart is all a switch needs there.
    const uint32_t forced_at_start = sonora::forced_rate_from(std::getenv("SONORA_FORCED_RATE"));
    std::unique_ptr<sonora::ServerRate> server_rate;
    if (backend_name == "jack") {
        server_rate = std::make_unique<sonora::PipeWireServerRate>(std::getenv("PATH"));
    }
    const sonora::backend::BackendConfig backend_config{
        "sonora", static_cast<uint32_t>(cfg.track_count),
        std::max({2u, probe_output, output_ports}), cfg.sample_rate, capture_device};
    bool opened = audio->open(backend_config, callback, backend_error);
    // A force an engine left when it was killed (ADR-0270) holds the server
    // at its session's rate; this engine was not started to keep it.
    if (!opened && server_rate && forced_at_start == 0 && rate_refusal(backend_error)) {
        std::fprintf(stderr, "sonora: %s; letting go of a sample rate a previous engine forced\n",
                     backend_error.c_str());
        sonora::release_server_rate(*server_rate);
        for (int i = 0; i < 150 && !graph_runs_at(backend_name, cfg.sample_rate); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        opened = audio->open(backend_config, callback, backend_error);
    }
    if (!opened || !audio->activate(backend_error)) {
        std::fprintf(stderr, "sonora: %s\n", backend_error.c_str());
        // Interactive starts with no device and says so; it opens one when
        // the operator picks it or the audio comes up (ADR-0248).
        if (record_seconds > 0.0) return 1;
    }
    audio->connect_inputs_in_order();
    int connected = wait_for_inputs(*audio, wait_left);
    // The wait is over with nothing connected, by the interface or by hand:
    // the laptop's own audio, if it is the only device, rather than an
    // engine that records nothing until the interface it may never get.
    if (connected == 0 && !audio->fatal() && capture_device.empty() && audio->has_backend()) {
        const sonora::Fallback fallback = sonora::fall_back_after_wait(*audio);
        if (!fallback.ok) {
            std::fprintf(stderr, "sonora: %s.\n", fallback.error.c_str());
            if (record_seconds > 0.0) return 1;
        }
        if (!fallback.device.empty()) {
            capture_device = fallback.device;
            onboard_notice = fallback.notice;
            if (!onboard_notice.empty()) {
                std::fprintf(stderr, "sonora: %s\n", onboard_notice.c_str());
            }
            connected = connect_and_settle(*audio);
        }
    }
    // Every track would record silence. Recording nothing while saying
    // nothing is the one outcome the operator must never get.
    if (connected == 0 && !audio->fatal()) {
        const std::string why =
            sonora::why_no_inputs(*audio, capture_device, session.tracks().size());
        // A device named and still absent after the wait is most likely
        // misspelled, and waiting longer will not fix that. Nor will a
        // choice between interfaces that nobody made.
        std::vector<sonora::backend::PortInfo> chosen;
        std::string several;
        // Interactive carries on and shows it, for the operator to pick a
        // device (ADR-0248).
        if (device_named ||
            !sonora::backend::select_device(audio->physical_capture_ports(), "",
                                            chosen, several)) {
            std::fprintf(stderr, "sonora: %s.\n", why.c_str());
            if (record_seconds > 0.0) return 1;
        } else if (record_seconds <= 0.0) {
            // Headless says it once, as its refusal; interactive draws it.
            std::fprintf(stderr, "sonora: no capture ports are connected: %s.\n",
                         why.c_str());
        }
    }
    control.output_count = std::max({2u, probe_output, output_ports});
    // ADR-0273: Hello names each output as the device does.
    control.output_names = sonora::output_names_of(audio->physical_playback_ports(),
                                                   audio->capture_device(), control.output_count);
    control.ltc_tap = &ltc_tap;
    if (!choose_latency(session, *audio, input_latency, probe_output, probe_input,
                        latency_file_given, control)) {
        return 2;
    }
    session.disk().start();
    // Separate from the capture writer: a slow read never delays a drain.
    session.reader().start();

    // The document's tracks, not the engine's capacity: an idle engine
    // track would record a file no track shows (ADR-0271).
    const auto armable = static_cast<std::size_t>(session.config().document_tracks());
    for (const int t : arm_tracks) {
        if (static_cast<std::size_t>(t) >= armable) {
            std::fprintf(stderr, "sonora: --arm %d: there are %zu tracks\n", t + 1, armable);
            return 2;
        }
    }
    // What --place puts on the timeline is where the server's one document
    // starts, so it is what plays, what every interface shows and what an
    // edit changes.
    if (!place_files.empty()) {
        sonora::model::Document document(sonora::engine_document(session));
        std::vector<sonora::model::ReplicationUpdate> placed;
        std::string why;
        for (std::size_t i = 0; i < place_files.size(); ++i) {
            if (!sonora::place_file(document, *session.folder(), place_files[i], i, placed, why)) {
                std::fprintf(stderr, "sonora: --place: %s\n", why.c_str());
                return 2;
            }
        }
        control.initial_document = std::make_shared<sonora::model::Snapshot>(document.current());
    }
    // A new session is Master only until the operator makes tracks (owner,
    // 2026-11-15). The engine's tracks stay sized above: they are the record
    // slots the audio thread was built for, and a track made later records
    // into its input's slot without allocating there. Asked-for tracks, a
    // headless take and --place still get one model track per slot.
    if (!control.initial_document && !tracks_given && record_seconds <= 0.0 && !arm_all &&
        arm_tracks.empty()) {
        control.initial_document =
            std::make_shared<sonora::model::Snapshot>(sonora::engine_document(session, 0));
    }
    control.input_monitoring = !no_input_monitoring;

    // Before every take, headless or from a key: when no armed track has
    // anything connected, every file would be silence.
    const sonora::MayRecord may_record = [&session, &audio,
                                          &capture_device](std::string& why) {
        bool armed = false;
        for (std::size_t i = 0; i < session.tracks().size(); ++i) {
            if (!session.tracks()[i]->rec_armed()) continue;
            armed = true;
            if (audio->input_connected(session.tracks()[i]->input())) return true;
        }
        // start_recording() says "no track is armed" better than this would.
        if (!armed) return true;
        why = "no armed track has an input connected (" +
              sonora::why_no_inputs(*audio, capture_device, session.tracks().size()) +
              ")";
        return false;
    };

    // Over several interfaces a take waits for every follower's lock.
    const sonora::MayRecord gated_record = multi ? multi->host().gate_record(may_record) : may_record;
    if (record_seconds > 0.0) {
        control.may_record = gated_record;
        sonora::InProcessEngine engine(session, audio.get(), std::move(control));
        const int rc = run_headless(session, *audio, engine, record_seconds, connected,
                                    capture_device, arm_all, arm_tracks);
        engine.shutdown();
        sonora::arm_exit_watchdog(kTeardownSeconds, kTeardownHung);
        audio->deactivate();
        engine.server().after_deactivate();
        return rc;
    }

    // Before the server exists, so the mix it applies at start already
    // sees them armed (--no-input-monitoring).
    if (arm_all) {
        const auto armed = static_cast<std::size_t>(session.config().document_tracks());
        for (std::size_t i = 0; i < armed && i < session.tracks().size(); ++i) {
            session.tracks()[i]->set_rec_armed(true);
        }
    }
    for (const int t : arm_tracks) {
        session.tracks()[static_cast<std::size_t>(t)]->set_rec_armed(true);
    }

    // What the old terminal loop checked once a second, now on the engine's
    // control thread: while nothing is connected the interface is looked
    // for, so one plugged in after the start-up wait is still picked up,
    // and the interface is told what is missing for as long as it is.
    std::string inputs_missing_said = "(unset)";
    std::string outputs_missing_said;
    bool late_usb_said = false;
    control.may_record = gated_record;
    control.housekeeping = [&](sonora::EngineControlServer& server) {
        const auto notice = [&server](sonora::api::EventKind kind, const std::string& text) {
            sonora::api::EngineEvent e;
            e.kind = kind;
            e.text = text;
            server.post_event(e);
        };
        std::string fallback_error;
        // No stream yet (no audio server, the card named not there): tried
        // again each period, so the engine records once its audio comes up.
        const bool stream_open = audio->try_open(capture_device, fallback_error);
        if (stream_open && audio->connected_input_count() == 0) {
            audio->connect_inputs_in_order();
            // A device that appeared only after the wait gets the same
            // fallback; several are named on screen instead of exiting, so
            // the unit does not restart into the same choice.
            if (audio->connected_input_count() == 0 && capture_device.empty()) {
                const sonora::Fallback f = sonora::fall_back_after_wait(*audio);
                fallback_error = f.error;
                if (!f.notice.empty()) {
                    capture_device = f.device;
                    onboard_notice = f.notice;
                    notice(sonora::api::EventKind::Notice, onboard_notice);
                    std::fprintf(stderr, "sonora: %s\n", onboard_notice.c_str());
                }
                if (!f.device.empty()) audio->connect_inputs_in_order();
            }
        }
        // After the inputs, so the outputs follow the capture card.
        const std::string no_outputs = stream_open ? sonora::connect_outputs(*audio) : "";
        if (no_outputs != outputs_missing_said && !no_outputs.empty()) {
            notice(sonora::api::EventKind::Notice, no_outputs);
            std::fprintf(stderr, "sonora: %s\n", no_outputs.c_str());
        }
        outputs_missing_said = no_outputs;
        const int connected_now = audio->connected_input_count();
        const std::string missing =
            connected_now != 0 ? std::string()
            : !fallback_error.empty()
                ? fallback_error
                : sonora::why_no_inputs(*audio, capture_device, session.tracks().size());
        if (missing != inputs_missing_said) {
            notice(sonora::api::EventKind::InputsMissing, missing);
            inputs_missing_said = missing;
        }
        server.set_inputs_connected(static_cast<uint32_t>(connected_now), true);
        for (std::size_t i = 0; i < session.tracks().size(); ++i) {
            server.set_input_connected(static_cast<uint32_t>(i),
                                       audio->input_connected(session.tracks()[i]->input()));
        }
        // On onboard, an interface plugged in later is not switched to.
        if (!onboard_notice.empty() && !late_usb_said) {
            const std::string late =
                sonora::late_usb_notice(audio->physical_capture_ports());
            if (!late.empty()) {
                notice(sonora::api::EventKind::Notice, late);
                std::fprintf(stderr, "sonora: %s\n", late.c_str());
                late_usb_said = true;
            }
        }
    };
    control.devices = audio.get();
    control.device_set = multi ? &multi->host() : nullptr;
    // Two 60 s stereo slots at the session rate (ADR-0260 §4).
    control.loop_preview_seconds = sonora::api::kLoopPreviewMaxSeconds;
    // engine.rate.switch (ADR-0270). Only a JACK client runs on a server
    // whose rate the engine moves; ALSA opens the card at the rate it is
    // started with, and the restart is all a switch needs there.
    sonora::RateSwitch::Hooks rate_hooks;
    rate_hooks.server = server_rate.get();
    rate_hooks.streaming = [&audio]() { return audio->buffer_frames() != 0 && !audio->fatal(); };
    rate_hooks.stopped = [&audio]() { return audio->fatal(); };
    if (server_rate) {
        rate_hooks.runs_at = [backend_name](uint32_t rate) {
            return graph_runs_at(backend_name, rate);
        };
    }
    rate_hooks.pause = []() { std::this_thread::sleep_for(std::chrono::milliseconds(20)); };
    rate_hooks.forced_at_start = forced_at_start;
    rate_hooks.running_rate = cfg.sample_rate;
    sonora::RateSwitch rate_switch(std::move(rate_hooks));
    control.switch_rate = [&rate_switch](uint32_t rate, std::string& why) {
        return rate_switch.request(rate, why);
    };
    control.device_switched = [&](const std::string& device) {
        capture_device = audio->in_use();
        // The operator chose: the onboard fallback no longer stands.
        onboard_notice.clear();
        late_usb_said = false;
        settings_store.use_device(device);
    };

    // The state block in shared memory that every interface maps read-only.
    // Sized here, once, for the session's tracks.
    std::string region_error;
    const std::unique_ptr<sonora::platform::SharedRegion> state =
        sonora::platform::SharedRegion::create(
            "sonora-state",
            sonora::api::state_block_bytes(static_cast<uint32_t>(session.tracks().size()),
                                           session.max_buses()),
            region_error);
    if (!state) {
        std::fprintf(stderr, "sonora: cannot create the shared state block: %s\n",
                     region_error.c_str());
        session.stop();
        sonora::arm_exit_watchdog(kTeardownSeconds, kTeardownHung);
        audio->deactivate();
        return 1;
    }
    control.state_memory = state->writable_data();
    control.state_memory_bytes = state->bytes();
    // The plugin host beside this binary, as the image installs it; without
    // one the engine still records and plays, every insert shown faulted.
    if (control.plugin_host.empty()) {
        const std::string dir = sonora::platform::executable_dir();
        const std::string host = dir.empty() ? std::string() : dir + "/sonora-plugin-host";
        if (!host.empty() && ::access(host.c_str(), X_OK) == 0) control.plugin_host = host;
    }
    // The catalog cache (ADR-0012, amendment of 2026-10-19, change A and
    // Q2): resolved here and passed down; an empty --plugin-cache keeps
    // the catalog in memory.
    if (!plugin_cache_given) control.plugin_cache = sonora::default_plugin_cache(sonora::platform::user_cache_dir());
    // The operator's block list (amendment of 2026-11-03): a setting, not
    // regenerable, so beside the round trip rather than in the cache.
    if (!plugin_block_list_given)
        control.plugin_block_list = sonora::default_plugin_block_list(sonora::platform::user_config_dir());
    // Windows plug-ins through yabridge (ADR-0017 Y4): the prefix their
    // probes and chains run in, created before the first scan that lists
    // one.
    control.plugin_wine_prefix = sonora::default_wine_prefix(std::getenv("WINEPREFIX"), std::getenv("HOME"));
    control.plugin_wine_prefix_command = sonora::wine_prefix_command(std::getenv("PATH"));
    control.plugin_wine_server_wait_command = sonora::wine_server_wait_command(std::getenv("PATH"));
    {
        std::ifstream os_release("/etc/os-release");
        std::ostringstream text;
        text << os_release.rdbuf();
        control.plugin_build_id = sonora::image_build_id(text.str());
    }

    // The one that holds the folder lock: a Load enters its session's folder
    // through it, so the lock moves with the session.
    control.active_folder = &active_folder;
    sonora::EngineControlServer server(session, audio.get(), std::move(control));
    // Kept on screen for the whole session, by every interface that ever
    // connects: the operator must not take the laptop's microphone for the
    // interface.
    for (const std::string* line : {&onboard_notice, &record_folder_notice}) {
        if (line->empty()) continue;
        sonora::api::EngineEvent e;
        e.kind = sonora::api::EventKind::Notice;
        e.text = *line;
        server.post_event(e);
    }
    for (const std::string& line : recovered) {
        sonora::api::EngineEvent e;
        e.kind = sonora::api::EventKind::Notice;
        e.text = line;
        server.post_event(e);
    }
    server.start();
    sonora::ControlSocketServer sockets(server, *state, std::move(listener));
    sockets.start();
    std::printf("sonora: engine listening on %s\n", sockets.endpoint().c_str());
    std::fflush(stdout);

    // On a terminal, and unless told otherwise, the terminal interface: a
    // child process on the same tty, so the appliance's console still has
    // one. Its quit key ends the session; its crash does not, and it is
    // started again while the take goes on.
    if (tui_path.empty()) {
        const std::string dir = sonora::platform::executable_dir();
        if (!dir.empty()) tui_path = dir + "/sonora-tui";
    }
    const bool want_tui = !headless && ::isatty(STDIN_FILENO) == 1;
    const bool have_tui = !tui_path.empty() && ::access(tui_path.c_str(), X_OK) == 0;
    if (want_tui && !have_tui) {
        std::fprintf(stderr,
                     "sonora: no terminal interface at %s; running headless. Interfaces"
                     " connect to %s.\n",
                     tui_path.c_str(), sockets.endpoint().c_str());
    }
    std::vector<std::string> tui_argv = {tui_path, "--control-socket", sockets.endpoint()};
    if (!keymap_path.empty()) {
        tui_argv.push_back("--keymap");
        tui_argv.push_back(keymap_path);
    }
    std::unique_ptr<sonora::platform::ChildProcess> tui;
    const auto start_tui = [&]() {
        std::string err;
        tui = sonora::platform::ChildProcess::spawn(tui_argv, {}, err);
        if (!tui) std::fprintf(stderr, "sonora: %s\n", err.c_str());
    };
    if (want_tui && have_tui) start_tui();

    int tui_starts = tui ? 1 : 0;
    while (!sonora::platform::quit_requested()) {
        if (rate_switch.restart_rate() != 0) break;
        // The backend stopped calling the session. The interface shows why
        // and leaves; the take is closed below and the unit restarts us.
        // Not while a rate switch moves the server: that stop is the switch's.
        if (audio->fatal() && !rate_switch.switching()) {
            if (tui) tui->wait(3000);
            break;
        }
        if (tui && !tui->running()) {
            // Its quit key: the session ends, as it always has on the tty.
            if (tui->exited_normally() && tui->exit_code() == 0) break;
            // A key map it refuses at once is a startup error, as it was
            // when the engine loaded the map itself; restarting cannot fix it.
            if (tui->exited_normally() && tui->exit_code() == 2 && tui_starts == 1) {
                std::fprintf(stderr, "sonora: the terminal interface refused its options\n");
                break;
            }
            std::fprintf(stderr,
                         "sonora: the terminal interface stopped (%s %d); the engine and"
                         " any take carry on, and it is started again\n",
                         tui->exited_normally() ? "exit" : "signal",
                         tui->exited_normally() ? tui->exit_code() : tui->signal_number());
            ::usleep(1000000);
            start_tui();
            ++tui_starts;
        }
        ::usleep(50000);
    }
    if (tui) {
        tui->terminate();
        if (!tui->wait(2000)) tui->kill();
        tui->wait(-1);
    }

    // No command runs while the take closes, and no interface is attached.
    sockets.stop();
    server.stop();
    // stop() says on stderr why a take failed, and the terminal is already
    // the operator's again.
    const bool take_ok = session.stop();
    // To the journal on the appliance: where the sync's cost on the stick
    // is measured while the operator records.
    if (session.disk().checkpoints() > 0) {
        std::printf("sonora: longest checkpoint %.1f ms over %u checkpoint passes\n",
                    static_cast<double>(session.disk().longest_checkpoint_ns()) / 1e6,
                    static_cast<unsigned>(session.disk().checkpoints()));
    }
    sonora::arm_exit_watchdog(kTeardownSeconds, kTeardownHung);
    audio->deactivate();
    server.after_deactivate();
    // The folder in use now: a Load moves the session from cfg.dir.
    if (active_folder.fresh()) {
        // Removed as the engine exits (ActiveFolder's destructor).
        std::printf("sonora: nothing was put in %s; it is removed\n", session.folder()->c_str());
    } else {
        std::printf("sonora: session written to %s\n", session.folder()->c_str());
    }

    if (rate_switch.restart_rate() != 0) {
        restart_rate = rate_switch.restart_rate();
        restart_forced = rate_switch.forced();
        return 0;
    }
    // A process a switch started lets the server go back to its own rate as
    // it leaves, so the next start, the unit's at its default rate, finds
    // the server there.
    if (forced_at_start != 0 && server_rate) sonora::release_server_rate(*server_rate);

    // The server dying, or changing rate or buffer size, stops the callback
    // without stopping us. The take is closed, so what was captured is a
    // valid file; the service unit restarts us against a fresh server.
    if (audio->fatal()) {
        std::fprintf(stderr, "sonora: %s.\n", audio->fatal_reason().c_str());
        return 1;
    }
    // A quit or SIGTERM in the middle of a failed take is not a clean exit.
    return take_ok ? 0 : 1;
}

int main(int argc, char** argv) {
    uint32_t restart_rate = 0;
    bool restart_forced = false;
    const int rc = run_engine(argc, argv, restart_rate, restart_forced);
    if (restart_rate == 0) return rc;
    std::printf("sonora: starting again at %u Hz\n", restart_rate);
    std::fflush(stdout);
    std::fflush(stderr);
    const std::vector<std::string> args(argv, argv + argc);
    std::string why;
    sonora::restart_engine(args, restart_rate, restart_forced, why);
    std::fprintf(stderr, "sonora: could not start again at %u Hz: %s\n", restart_rate, why.c_str());
    // Nothing will hold the forced rate now: the server goes back as it was.
    if (restart_forced) {
        sonora::PipeWireServerRate server(std::getenv("PATH"));
        sonora::release_server_rate(server);
    }
    return 1;
}
