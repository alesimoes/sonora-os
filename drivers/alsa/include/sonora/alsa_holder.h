// SPDX-License-Identifier: GPL-3.0-or-later
//
// Who holds a card that would not open. An EBUSY open says only "busy"; the
// operator needs the program's name and the command that frees the card.
// Pure over System::read_text so a fake card with canned /proc text tests it.
#pragma once

#include <cctype>
#include <cstdlib>
#include <string>

#include "sonora/alsa_device.h"

namespace sonora::alsa {

struct Holder {
    long pid = 0;
    std::string comm;
};

namespace detail {

// "hw:CARD=UMC1820,DEV=0" -> "UMC1820"; "hw:1,0" -> "1". /proc/asound/<id>
// is a symlink to cardN, so an id needs no lookup of its index.
inline std::string card_of_pcm(const std::string& pcm) {
    std::string w = pcm.substr(pcm.find(':') == std::string::npos ? 0 : pcm.find(':') + 1);
    if (w.rfind("CARD=", 0) == 0) w = w.substr(5);
    return w.substr(0, w.find(','));
}

inline std::string trim(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    std::size_t i = 0;
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    return s.substr(i);
}

// owner_pid of a substream's status file; 0 when it is closed or unreadable.
inline long owner_pid(const std::string& status) {
    const std::size_t at = status.find("owner_pid");
    if (at == std::string::npos) return 0;
    const std::size_t colon = status.find(':', at);
    if (colon == std::string::npos) return 0;
    return std::strtol(status.c_str() + colon + 1, nullptr, 10);
}

}  // namespace detail

// The program with the card's PCM open, looking at `capture_first`'s
// direction before the other one. False when /proc names nobody (closed, not
// readable, or the holder is another user's and hides its pid).
inline bool find_holder(System& sys, const std::string& pcm, bool capture_first, Holder& out) {
    const std::string card = detail::card_of_pcm(pcm);
    if (card.empty()) return false;
    const bool numeric = card.find_first_not_of("0123456789") == std::string::npos;
    const std::string dir = "/proc/asound/" + (numeric ? "card" + card : card) + "/";
    const char* order[2] = {capture_first ? "pcm0c" : "pcm0p", capture_first ? "pcm0p" : "pcm0c"};
    for (const char* sub : order) {
        const long pid = detail::owner_pid(sys.read_text(dir + sub + "/sub0/status"));
        if (pid <= 0) continue;
        const std::string comm =
            detail::trim(sys.read_text("/proc/" + std::to_string(pid) + "/comm"));
        if (comm.empty()) continue;
        out.pid = pid;
        out.comm = comm;
        return true;
    }
    return false;
}

// The sentence appended to a busy-card error: the holder and, for the
// audio servers we know, how to stop it. Empty when nobody was found.
inline std::string holder_hint(const Holder& h) {
    const std::string who = h.comm + " (pid " + std::to_string(h.pid) + ")";
    const std::string unit_stop = "systemctl --user stop ";
    // pipewire's thread is named "pipewire" and pulse's server "pipewire-pulse";
    // both come back through their sockets, so the sockets go first.
    if (h.comm.rfind("pipewire", 0) == 0 || h.comm == "wireplumber") {
        return "; in use by " + who + "; stop it with " + unit_stop +
               "pipewire.socket pipewire-pulse.socket pipewire.service "
               "pipewire-pulse.service wireplumber.service";
    }
    if (h.comm == "pulseaudio") {
        return "; in use by " + who + "; stop it with " + unit_stop +
               "pulseaudio.socket pulseaudio.service";
    }
    if (h.comm.rfind("jackd", 0) == 0 || h.comm == "jackdbus") {
        return "; in use by " + who + "; stop the JACK server (jack_control stop, or quit jackd)";
    }
    return "; in use by " + who;
}

}  // namespace sonora::alsa
