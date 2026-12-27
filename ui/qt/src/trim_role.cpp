// SPDX-License-Identifier: GPL-3.0-or-later
#include "trim_role.h"

#include <algorithm>

namespace sonora::ui {

namespace {

struct Words {
    const char* role;
    std::vector<std::string> words;
};

const std::vector<Words>& table() {
    static const std::vector<Words> t = {
        {"Snare", {"snare", "caixa"}},
        {"Kick", {"kick", "bumbo", "bombo"}},
        {"Toms", {"tom", "toms", "tons"}},
        {"Overheads", {"overhead", "overheads", "overs", "oh"}},
        {"Bass", {"bass", "baixo"}},
        {"Guitar", {"guitar", "guitars", "guitarra", "guitarras", "guit", "gtr", "rhythm", "riff"}},
        {"Vocal", {"vocal", "vocals", "voz", "vozes", "vox", "voice"}},
        {"Keys", {"keys", "keyboard", "piano", "teclado", "teclas"}},
        {"Mix", {"master", "mix", "mixbus"}},
    };
    return t;
}

// The name's words: ASCII letters lower-cased, everything else a break, so
// "Kick 01" and "Kick_in" both hold "kick".
std::vector<std::string> words_of(const std::string& name) {
    std::vector<std::string> out(1);
    for (const char c : name) {
        const bool upper = c >= 'A' && c <= 'Z', lower = c >= 'a' && c <= 'z';
        if (upper || lower) out.back() += upper ? static_cast<char>(c - 'A' + 'a') : c;
        else if (!out.back().empty()) out.emplace_back();
    }
    return out;
}

}  // namespace

int trim_role_for(const std::string& track_name, const std::vector<std::string>& labels) {
    const std::vector<std::string> name = words_of(track_name);
    const char* found = nullptr;
    for (const Words& each : table()) {
        const bool hit = std::any_of(name.begin(), name.end(), [&](const std::string& w) {
            return std::find(each.words.begin(), each.words.end(), w) != each.words.end();
        });
        if (!hit) continue;
        if (found != nullptr) return -1;  // "Kick Bass": the operator says
        found = each.role;
    }
    if (found == nullptr) return -1;
    const auto at = std::find(labels.begin(), labels.end(), found);
    return at == labels.end() ? -1 : static_cast<int>(at - labels.begin());
}

}  // namespace sonora::ui
