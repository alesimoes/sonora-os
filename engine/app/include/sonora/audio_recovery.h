// SPDX-License-Identifier: GPL-3.0-or-later
//
// The audio stream lost and found while the engine runs (ADR-0248, amendment
// of 2026-12-27). A laptop's suspend stops the stream for good; the desktop
// launcher starts no second engine for it as the appliance's unit does, so
// the engine sets the dead stream aside and opens a new one itself. Control
// thread only.
#pragma once

#include <cstdint>
#include <string>

namespace sonora {

class SwitchableBackend;

class AudioRecovery {
public:
    explicit AudioRecovery(SwitchableBackend& audio) : audio_(audio) {}

    // Sets the stopped stream aside. `capture_device` becomes the device it
    // recorded from: without that the default policy would take the laptop's
    // microphone in the seconds an interface needs to come back. False when
    // the stream had not stopped.
    bool let_go(std::string& capture_device);

    // After each attempt to open: what to tell the operator, once, when the
    // stream is back; empty otherwise. `stay` is set when it must stay on
    // screen: the server came back with another buffer, and the plug-ins
    // were started for the old one.
    std::string found(bool& stay);

private:
    SwitchableBackend& audio_;
    bool lost_ = false;
    uint32_t period_ = 0;
};

}  // namespace sonora
