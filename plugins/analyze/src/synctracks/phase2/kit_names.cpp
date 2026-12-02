// SPDX-License-Identifier: GPL-3.0-or-later
#include "synctracks/phase2/kit_names.h"

#include <cctype>
#include <cstring>

namespace sonora::analyze::synctracks::phase2 {

namespace {

// Whole words (after trailing digits and a trailing L/R side are dropped).
const char* const kDrumWords[] = {
    "kick", "kik", "bd", "bumbo", "bombo", "bmb", "bassdrum",                 // kick
    "snare", "sn", "sd", "caixa", "cx",                                       // snare
    "hat", "hats", "hh", "hihat", "chimbal", "ch",                            // hi-hat
    "tom", "toms", "floor", "ft", "surdo",                                    // toms
    "oh", "ohs", "over", "overs", "room", "rooms", "amb",                     // overheads, room
    "ride", "crash", "splash", "china",                                       // cymbals
    "kit", "bat", "batera"};                                                  // the kit itself
// Stems: any word starting with one ("baterias", "overheads", "pratos").
const char* const kDrumStems[] = {"drum", "bateri", "overhead", "cymbal", "prato", "kick", "snare", "hihat", "ambien"};
// Other instruments, by stem: "teclados", "guitarras", "baixol", "vocals".
const char* const kOtherStems[] = {
    "tecla", "key", "piano", "synth", "sinte", "organ", "orgao", "pad",       // keyboards
    "guit", "gtr", "violao", "baix", "bass",                                  // guitars, bass
    "voz", "vox", "voc", "voice", "coro", "choir",                            // voices
    "guia", "guide", "click", "clique", "mix",                                // guide, click, mixes
    "sax", "horn", "metais", "trompet", "trumpet", "string", "cordas", "violin",
    "perc", "shaker", "pandeir", "conga", "bongo"};                           // percussion

bool starts_with(const std::string& s, const char* stem) {
    return s.compare(0, std::strlen(stem), stem) == 0;
}

bool is_word(const std::string& s) {
    for (const char* w : kDrumWords)
        if (s == w) return true;
    for (const char* w : kDrumStems)
        if (starts_with(s, w)) return true;
    return false;
}

bool is_drum(const std::string& t) {
    std::string s = t;
    while (!s.empty() && std::isdigit(static_cast<unsigned char>(s.back()))) s.pop_back();
    if (s.empty()) return false;
    if (s == "t" && s.size() < t.size()) return true;  // T1..T9: the toms
    if (is_word(s)) return true;
    // A side glued on: "OHL", "OverR".
    if (s.size() >= 3 && (s.back() == 'l' || s.back() == 'r')) return is_word(s.substr(0, s.size() - 1));
    return false;
}

bool is_other(const std::string& t) {
    for (const char* w : kOtherStems)
        if (starts_with(t, w)) return true;
    return false;
}

// Latin-1 letters in UTF-8 (0xC3 xx) to their ASCII base; anything else not
// ASCII becomes a separator.
char fold(unsigned char b) {
    static const char upper[] = "AAAAAA?CEEEEIIII?NOOOOO??UUUU???";  // 0x80..0x9F
    static const char lower[] = "aaaaaa?ceeeeiiii?nooooo??uuuu???";  // 0xA0..0xBF
    if (b >= 0x80 && b <= 0x9F) return upper[b - 0x80];
    if (b >= 0xA0 && b <= 0xBF) return lower[b - 0xA0];
    return '?';
}

std::string ascii(const std::string& name) {
    std::string f;
    for (std::size_t i = 0; i < name.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(name[i]);
        if (c < 0x80) {
            f.push_back(char(c));
        } else if (c == 0xC3 && i + 1 < name.size()) {
            f.push_back(fold(static_cast<unsigned char>(name[++i])));
        } else {
            f.push_back(' ');
        }
    }
    return f;
}

bool up(char c) { return std::isupper(static_cast<unsigned char>(c)) != 0; }
bool low(char c) { return std::islower(static_cast<unsigned char>(c)) != 0; }

}  // namespace

std::vector<std::string> name_tokens(const std::string& name) {
    const std::string f = ascii(name);
    std::vector<std::string> out;
    std::string cur;
    auto flush = [&] {
        if (!cur.empty()) out.push_back(cur);
        cur.clear();
    };
    for (std::size_t i = 0; i < f.size(); ++i) {
        const char c = f[i];
        if (!std::isalnum(static_cast<unsigned char>(c))) {
            flush();
            continue;
        }
        if (!cur.empty() && i > 0) {
            const char p = f[i - 1];
            // "BaixoL" -> Baixo L; "CXVerb" -> CX Verb.
            if ((low(p) && up(c)) || (up(p) && up(c) && i + 1 < f.size() && low(f[i + 1]))) flush();
        }
        cur.push_back(char(std::tolower(static_cast<unsigned char>(c))));
    }
    flush();
    // "Bass Drum" is a kick, not a bass.
    std::vector<std::string> merged;
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (out[i] == "bass" && i + 1 < out.size() && starts_with(out[i + 1], "drum")) {
            merged.push_back("bassdrum");
            ++i;
        } else {
            merged.push_back(out[i]);
        }
    }
    return merged;
}

NameKind name_kind(const std::string& name) {
    bool drum = false;
    for (const std::string& t : name_tokens(name)) {
        if (is_drum(t)) drum = true;
        else if (is_other(t)) return NameKind::other;
    }
    return drum ? NameKind::drum : NameKind::neutral;
}

NameKind track_kind(const std::string& name, const std::vector<std::string>& groups) {
    const NameKind own = name_kind(name);
    if (own != NameKind::neutral) return own;
    NameKind by_group = NameKind::neutral;
    for (const std::string& g : groups) {
        const NameKind k = name_kind(g);
        if (k == NameKind::drum) return NameKind::drum;
        if (k == NameKind::other) by_group = NameKind::other;
    }
    // "Audio 5" in the guitars' group is a guitar.
    return by_group;
}

}  // namespace sonora::analyze::synctracks::phase2
