// SPDX-License-Identifier: GPL-3.0-or-later
//
// The engine moved to a session's sample rate (ADR-0270): engine/app's half
// of engine.rate.switch. The session, its plug-ins and the backend are sized
// for one rate, so the engine does not change rate under them: it asks the
// audio server for the new rate, sees its own stream stop for it, and leaves
// its main loop so main() starts the process again at that rate (execv).
//
// Control thread (request) and main thread (the loop's reads); nothing here
// is reached from Session::process().
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace sonora {

// The audio server's rate, as the engine can ask for it. PipeWire: the
// settings metadata's clock.force-rate and clock.allowed-rates.
class ServerRate {
public:
    virtual ~ServerRate() = default;
    // Asks the server to run at `rate`; 0 lets it go back to its own. False,
    // with `why`, when it could not be asked.
    virtual bool force(uint32_t rate, std::string& why) = 0;
    // Widens the rates the server accepts to the session rates (a stock
    // PipeWire allows only 48000, and may check a force against that), or
    // with `on` false gives the server its configured list back.
    virtual bool allow_session_rates(bool on, std::string& why) = 0;
};

// Gives the server back as it was: no force, its own allowed rates.
void release_server_rate(ServerRate& server);

class RateSwitch {
public:
    struct Hooks {
        // Null: nothing to move. ALSA opens the card at the session's rate
        // and the fake backend runs at any, so the restart is the switch.
        ServerRate* server = nullptr;
        // Whether a stream runs now, which a server's rate change stops.
        std::function<bool()> streaming;
        // Whether that stream has stopped (the backend's fatal()): the
        // server changed its rate, to what is not yet known.
        std::function<bool()> stopped;
        // Whether the server's graph runs at `rate` now, asked of the server
        // as a new client sees it (not of the settings, which hold what was
        // asked). Empty: not asked.
        std::function<bool(uint32_t rate)> runs_at;
        // One wait step between looks; `steps` of them bound the wait.
        std::function<void()> pause;
        int steps = 150;
        // The rate this process forced at its start (SONORA_FORCED_RATE), 0
        // for none: what a refused switch puts back.
        uint32_t forced_at_start = 0;
        // The rate the engine runs at, for the refusal's words.
        uint32_t running_rate = 0;
    };

    explicit RateSwitch(Hooks hooks) : hooks_(std::move(hooks)) {}

    // Control thread. True: the server runs at `rate` (or there is none to
    // move) and restart_rate() is `rate`. False, with `why` for the
    // operator: nothing changed and the engine carries on as it was.
    bool request(uint32_t rate, std::string& why);

    // Main thread: the rate to start again at; 0 while none is asked.
    uint32_t restart_rate() const { return restart_rate_.load(std::memory_order_acquire); }
    // Main thread: a request is moving the server, so a stream that stops
    // now stopped for it and is not a failure to leave on.
    bool switching() const { return switching_.load(std::memory_order_acquire); }
    // Whether the restart is to carry SONORA_FORCED_RATE: a server was
    // moved, so the next process lets it go when it quits.
    bool forced() const { return hooks_.server != nullptr; }

private:
    Hooks hooks_;
    std::atomic<uint32_t> restart_rate_{0};
    std::atomic<bool> switching_{false};
    // A refused switch: the server as this process found it.
    void put_back();
};

// The command line to start again with: `args` with every "--rate HZ"
// replaced by one "--rate `rate`" at the end.
std::vector<std::string> restart_arguments(const std::vector<std::string>& args, uint32_t rate);

// SONORA_FORCED_RATE's value back as a rate, 0 when unset or not one.
uint32_t forced_rate_from(const char* env);

// PipeWire's settings metadata through pw-metadata, found on `path` (the
// environment's PATH). With no pw-metadata (a JACK server that is not
// PipeWire) force() refuses and says so.
class PipeWireServerRate final : public ServerRate {
public:
    explicit PipeWireServerRate(const char* path);
    bool force(uint32_t rate, std::string& why) override;
    bool allow_session_rates(bool on, std::string& why) override;

private:
    bool set(const char* key, const std::string& value, std::string& why);
    std::string program_;
};

// Replaces this process with the engine at `rate`: `args` through
// restart_arguments(), SONORA_FORCED_RATE set when `forced`. Returns only
// on failure, with `why`.
bool restart_engine(const std::vector<std::string>& args, uint32_t rate, bool forced,
                    std::string& why);

}  // namespace sonora
