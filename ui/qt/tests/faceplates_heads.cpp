// SPDX-License-Identifier: GPL-3.0-or-later
//
// test_faceplates: every classic head's panel has a control for what its
// circuit reads and for nothing else (ADR-0417 section 4). The circuit is
// asked, not its source text: every pot of every switch position, and every
// switch that changes the circuit, against the `keys` list its QML declares.
#include <cctype>

#include "../../../plugins/native/amp/tests/spice_heads/support.h"
#include "faceplates_common.h"

namespace faceplates {

namespace {

namespace heads = sonora::native::suites::amp_heads;
namespace amp = sonora::native::amp;

// The parameter behind each pot, in the order of amp::HeadKnob.
constexpr const char* kKnobKeys[] = {
    "gain",       "bass",     "middle",    "treble",   "presence",   "master",   "gain_2",
    "bass_2",     "middle_2", "treble_2",  "presence_2", "master_2", "gain_3",   "bass_3",
    "middle_3",   "treble_3", "presence_3", "master_3", "depth",     "cut",      "bright"};
static_assert(sizeof kKnobKeys / sizeof kKnobKeys[0] == amp::kHeadKnobCount, "a knob without its parameter");

struct Switch {
    const char* key;
    bool amp::HeadSwitches::*field;
};
const Switch kSwitches[] = {
    {"crunch", &amp::HeadSwitches::crunch},     {"cascade", &amp::HeadSwitches::cascade},
    {"boost", &amp::HeadSwitches::boost},       {"notch", &amp::HeadSwitches::notch},
    {"mode", &amp::HeadSwitches::modern},       {"rectifier", &amp::HeadSwitches::tube_rectifier},
    {"tubes", &amp::HeadSwitches::pentodes},    {"power", &amp::HeadSwitches::half_power},
};

void add_pots(const sonora::dsp::CircuitSpec& c, std::set<std::string>& out) {
    for (const sonora::dsp::Part& p : c.part) {
        if (p.kind == sonora::dsp::PartKind::End) break;
        if (p.kind == sonora::dsp::PartKind::Pot && p.control < amp::kHeadKnobCount) out.insert(kKnobKeys[p.control]);
    }
}

// A cascade head has no pots: a knob is read when turning it changes what
// HeadEngine plays.
void add_heard(const amp::HeadSpec& spec, std::set<std::string>& out) {
    std::vector<float> in(1024);
    for (std::size_t n = 0; n < in.size(); ++n) in[n] = static_cast<float>(0.1 * ((n * 7919 % 257) / 128.0 - 1.0));
    amp::HeadSpec loaded = spec;
    loaded.power.load.nominal_ohms = sonora::dsp::assumed(16);
    amp::HeadEngine e;
    if (!e.prepare(loaded, amp::HeadQuality::Eco, 48000.0, 2)) return;
    for (std::uint32_t k = 0; k < amp::kHeadKnobCount; ++k) {
        std::vector<float> low = in, high = in, l2 = in, h2 = in;
        amp::HeadKnobs knobs;
        knobs.pos[k] = 0.2;
        heads::play(e, knobs, low, l2);
        knobs.pos[k] = 0.8;
        heads::play(e, knobs, high, h2);
        if (low != high) out.insert(kKnobKeys[k]);
    }
}

std::set<std::string> read_by_the_circuit(std::uint32_t head) {
    std::set<std::string> out;
    const std::uint32_t channels = heads::facts_of(head).channels;
    for (const heads::Position& p : heads::positions(head, channels)) {
        for (std::uint32_t i = 0; i < p.spec.cells; ++i) add_pots(p.spec.cell[i], out);
        add_pots(p.spec.inverter, out);
        if (p.spec.cascade.voicing != nullptr) add_heard(p.spec, out);
        // A switch is read when throwing it, from here, gives another circuit.
        for (const Switch& s : kSwitches) {
            amp::HeadSwitches thrown = p.switches;
            thrown.*s.field = !(thrown.*s.field);
            if (heads::signature(amp::kHeads[head].spec(thrown)) != heads::signature(p.spec)) out.insert(s.key);
        }
        for (std::uint32_t c = 0; c < channels; ++c) {
            amp::HeadSwitches other = p.switches;
            other.channel = c;
            if (heads::signature(amp::kHeads[head].spec(other)) != heads::signature(p.spec)) out.insert("channel");
        }
    }
    return out;
}

// "crown head" -> FaceHeadCrownHead.qml
std::filesystem::path front_of(std::uint32_t head) {
    std::string name;
    bool upper = true;
    for (const char* c = amp::kHeads[head].name; *c != '\0'; ++c) {
        if (*c == ' ') {
            upper = true;
            continue;
        }
        name += upper ? static_cast<char>(std::toupper(static_cast<unsigned char>(*c))) : *c;
        upper = false;
    }
    return std::filesystem::path(SONORA_SOURCE_DIR) / "ui" / "qt" / "qml" / ("FaceHead" + name + ".qml");
}

// The strings of `readonly property var keys: [ ... ]`.
std::set<std::string> declared_by_the_panel(const std::filesystem::path& file) {
    std::ifstream in(file);
    std::stringstream s;
    s << in.rdbuf();
    const std::string qml = s.str();
    std::set<std::string> out;
    const std::size_t at = qml.find("property var keys:");
    if (at == std::string::npos) return out;
    const std::size_t end = qml.find(']', at);
    for (std::size_t q = qml.find('"', at); q < end; q = qml.find('"', q + 1)) {
        const std::size_t close = qml.find('"', q + 1);
        if (close == std::string::npos) break;
        out.insert(qml.substr(q + 1, close - q - 1));
        q = close;
    }
    return out;
}

}  // namespace

int head_keys() {
    int bad = 0;
    for (std::uint32_t h = 0; h < amp::kHeadCount; ++h) {
        const std::set<std::string> read = read_by_the_circuit(h);
        const std::set<std::string> panel = declared_by_the_panel(front_of(h));
        // A head that is not written reads nothing: a failure, not a pass.
        if (read.empty()) {
            std::fprintf(stderr, "FAIL %s: its circuit reads no control\n", amp::kHeads[h].name);
            ++bad;
            continue;
        }
        for (const std::string& key : read)
            if (panel.count(key) == 0) {
                std::fprintf(stderr, "FAIL %s: the panel has no control for \"%s\"\n", amp::kHeads[h].name, key.c_str());
                ++bad;
            }
        for (const std::string& key : panel)
            if (read.count(key) == 0) {
                std::fprintf(stderr, "FAIL %s: the panel draws \"%s\", which the circuit does not read\n",
                             amp::kHeads[h].name, key.c_str());
                ++bad;
            }
    }
    CHECK(bad == 0);
    return 0;
}

}  // namespace faceplates
