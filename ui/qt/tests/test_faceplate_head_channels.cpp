// SPDX-License-Identifier: GPL-3.0-or-later
//
// A head with more than one channel says which one plays: every control the
// selected channel's circuit does not read is faded, and touching a faded
// knob selects its channel. Which controls those are is asked of the circuits,
// so a panel cannot drift from them. SONORA_HEAD_SHOTS=<dir> saves a frame of
// each head.
#include <QGuiApplication>
#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include "../../../plugins/native/amp/tests/spice_heads/support.h"
#include "clarity_rig.h"
#include "faceplate_words.h"
#include "scenes/faceplate_catalog.h"
#include "theme.h"

using namespace sonora;
using namespace sonora::ui;
using namespace sonora::ui::test;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

namespace {

namespace heads = sonora::native::suites::amp_heads;
namespace amp = sonora::native::amp;

constexpr std::uint32_t kFirstHeadVoice = 5;
// The parameter behind each pot, in the order of amp::HeadKnob.
constexpr const char* kKnobKeys[] = {
    "gain",     "bass",     "middle",   "treble",     "presence", "master", "gain_2",
    "bass_2",   "middle_2", "treble_2", "presence_2", "master_2", "gain_3", "bass_3",
    "middle_3", "treble_3", "presence_3", "master_3", "depth",    "cut",    "bright"};
struct Switch {
    const char* key;
    bool amp::HeadSwitches::*field;
};
const Switch kSwitches[] = {{"crunch", &amp::HeadSwitches::crunch},
                            {"cascade", &amp::HeadSwitches::cascade},
                            {"boost", &amp::HeadSwitches::boost},
                            {"notch", &amp::HeadSwitches::notch}};

api::PluginInfo amp_plugin() {
    using facecat::choice;
    using facecat::knob;
    using facecat::toggle;
    std::vector<api::PluginParam> params = {
        choice("voice", "Voice",
               {"Capture", "Glass", "Tweed", "Crown", "Molten", "Razor", "Brass", "Crown head", "Anvil", "Chime",
                "Bulwark", "Forge", "Ember", "Apex"},
               "")};
    for (const char* key : {"input", "gate", "tight", "sag", "mix", "output", "depth", "cut"})
        params.push_back(knob(key, key, 0.0f, 10.0f, 5.0f, "", ""));
    for (const char* key : kKnobKeys)
        if (std::string(key) != "depth" && std::string(key) != "cut" && std::string(key) != "bright")
            params.push_back(knob(key, key, 0.0f, 10.0f, 5.0f, "", ""));
    for (const char* key : {"bright", "crunch", "cascade", "boost", "notch"})
        params.push_back(toggle(key, key, 0.0f, ""));
    for (const char* key : {"mode", "rectifier", "tubes", "power"})
        params.push_back(choice(key, key, {"a", "b"}, ""));
    api::PluginParam channel = choice("channel", "Channel", {"1", "2", "3"}, "");
    channel.default_value = 1.0f;
    params.push_back(channel);
    // The heads' panels are only used by a plug-in that has the cabinet too.
    params.push_back(toggle("cab", "Cabinet", 1.0f, ""));
    for (const char* key : {"cab_shape", "cab_speaker", "cab_mic", "cab_position"})
        params.push_back(choice(key, key, {"matched", "other"}, ""));
    params.push_back(knob("cab_distance", "Mic distance", 0.0f, 30.0f, 2.5f, "cm", ""));
    params.push_back(toggle("head_on", "Head", 1.0f, ""));
    params.push_back(toggle("cab_mic_on", "Mic on", 1.0f, ""));
    params.push_back(knob("normalise", "normalise", 0.0f, 10.0f, 5.0f, "", ""));
    for (const char* key : {"cab_box", "cab_low_cut", "cab_high_cut", "cab_trim", "cab_normalise"})
        params.push_back(toggle(key, key, 0.0f, ""));
    return facecat::entry("amp", "AS Amp", std::move(params), false);
}

// What the circuit of `head` reads with channel `step` chosen, whatever the
// other switches say.
std::set<std::string> read_on(std::uint32_t head, std::uint32_t step) {
    const std::uint32_t channels = heads::facts_of(head).channels;
    const std::uint32_t channel = std::min(step, channels - 1);
    std::set<std::string> out;
    const auto pots = [&out](const sonora::dsp::CircuitSpec& c) {
        for (const sonora::dsp::Part& p : c.part) {
            if (p.kind == sonora::dsp::PartKind::End) break;
            if (p.kind == sonora::dsp::PartKind::Pot && p.control < amp::kHeadKnobCount)
                out.insert(kKnobKeys[p.control]);
        }
    };
    for (const heads::Position& p : heads::positions(head, channels)) {
        if (p.switches.channel != channel) continue;
        for (std::uint32_t i = 0; i < p.spec.cells; ++i) pots(p.spec.cell[i]);
        pots(p.spec.inverter);
        if (p.spec.cascade.on)
            for (std::uint32_t knob : heads::heard_knobs(p.spec)) out.insert(kKnobKeys[knob]);
        for (const Switch& s : kSwitches) {
            amp::HeadSwitches thrown = p.switches;
            thrown.*s.field = !(thrown.*s.field);
            if (heads::signature(amp::kHeads[head].spec(thrown)) != heads::signature(p.spec)) out.insert(s.key);
        }
    }
    return out;
}

int value_step(ClarityRig& r, const char* key) {
    return r.inserts.panelValues().value(k(key)).toMap().value(k("step")).toInt();
}
double position(ClarityRig& r, const char* key) {
    return r.inserts.panelValues().value(k(key)).toMap().value(k("position")).toDouble();
}
void set(ClarityRig& r, const char* key, int to) {
    r.inserts.paramStep(k(key), to);
    r.settle();
    r.polish();
}

// The head's own front: the shelf below it has knobs of the same kind.
QQuickItem* front(ClarityRig& r, std::uint32_t head) {
    QString name;
    bool upper = true;
    for (const char* c = amp::kHeads[head].name; *c != '\0'; ++c) {
        if (*c == ' ') {
            upper = true;
            continue;
        }
        const QChar letter = QLatin1Char(*c);
        name += upper ? letter.toUpper() : letter;
        upper = false;
    }
    return named(r.root, k("faceHead") + name);
}

QQuickItem* control(QQuickItem* panel, const std::string& key) {
    QQuickItem* knob = named(panel, k("face_") + QString::fromStdString(key));
    return knob != nullptr ? knob : named(panel, k("faceToggle_") + QString::fromStdString(key));
}
bool faded(QQuickItem* item) {
    QQuickItem* drawing = named(item, k("faceDrawing"));
    return drawing != nullptr && drawing->opacity() < 0.9;
}

// Every head at every step of "channel": faded exactly where the circuit does
// not read, and no words over one another.
int marked(ClarityRig& r) {
    int bad = 0;
    for (std::uint32_t h = 0; h < amp::kHeadCount; ++h) {
        set(r, "voice", static_cast<int>(kFirstHeadVoice + h));
        QQuickItem* panel = front(r, h);
        CHECK(panel != nullptr);
        for (std::uint32_t step = 0; step < 3; ++step) {
            set(r, "channel", static_cast<int>(step));
            const std::set<std::string> read = read_on(h, step);
            std::vector<std::string> keys(std::begin(kKnobKeys), std::end(kKnobKeys));
            for (const Switch& s : kSwitches) keys.push_back(s.key);
            for (const std::string& key : keys) {
                QQuickItem* item = control(panel, key);
                if (item == nullptr || !item->isVisible()) continue;
                if (faded(item) == (read.count(key) != 0)) {
                    std::fprintf(stderr, "FAIL %s, channel step %u: \"%s\" is %s\n", amp::kHeads[h].name, step,
                                 key.c_str(), faded(item) ? "faded but plays" : "plain but does nothing");
                    ++bad;
                }
            }
            bad += overlapping_words(r.root, panel, amp::kHeads[h].name);
        }
    }
    CHECK(bad == 0);
    return 0;
}

void touch(ClarityRig& r, QQuickItem* item) {
    QTest::mouseClick(&r.view, Qt::LeftButton, {}, centre(item));
    r.settle();
    r.polish();
}

struct Touch {
    std::uint32_t voice;
    int from;
    const char* key;
    int to;
};
// A knob or switch of each group of each head with channels.
const Touch kTouches[] = {
    {5, 1, "gain", 0},     {5, 0, "gain_2", 1},  {5, 1, "bright", 0},   {5, 1, "crunch", 0},
    {8, 1, "middle", 0},   {8, 0, "middle_2", 1}, {10, 0, "bass_2", 1}, {10, 1, "gain_3", 2},
    {10, 2, "middle", 0},  {11, 1, "middle", 0}, {11, 0, "middle_2", 1}, {11, 0, "bright", 1},
    {11, 1, "boost", 0},   {13, 1, "middle", 0}, {13, 0, "middle_3", 2},
};

int touched(ClarityRig& r) {
    for (const Touch& t : kTouches) {
        set(r, "voice", static_cast<int>(t.voice));
        set(r, "channel", t.from);
        QQuickItem* item = control(front(r, t.voice - kFirstHeadVoice), t.key);
        CHECK(item != nullptr && faded(item));
        touch(r, item);
        if (value_step(r, "channel") != t.to || faded(item)) {
            std::fprintf(stderr, "FAIL voice %u: touching \"%s\" left the channel at %d\n", t.voice, t.key,
                         value_step(r, "channel"));
            return 1;
        }
    }
    // A drag on a faded knob selects the channel and turns the knob, both.
    set(r, "voice", 8);
    set(r, "channel", 1);
    QQuickItem* middle = control(front(r, 3), "middle");
    const double before = position(r, "middle");
    const QPoint from = centre(middle);
    QTest::mousePress(&r.view, Qt::LeftButton, {}, from);
    QTest::mouseMove(&r.view, from - QPoint(0, 20));
    QTest::mouseMove(&r.view, from - QPoint(0, 40));
    QTest::mouseRelease(&r.view, Qt::LeftButton, {}, from - QPoint(0, 40));
    r.settle();
    r.polish();
    CHECK(value_step(r, "channel") == 0);
    CHECK(position(r, "middle") > before);

    // The lit mark says the channel, and a click on the other one picks it.
    QQuickItem* one = named(front(r, 3), k("faceChannelMark_0"));
    QQuickItem* two = named(front(r, 3), k("faceChannelMark_1"));
    CHECK(one != nullptr && two != nullptr);
    CHECK(one->property("live").toBool() && !two->property("live").toBool());
    touch(r, two);
    CHECK(value_step(r, "channel") == 1);
    CHECK(two->property("live").toBool() && !one->property("live").toBool());
    return 0;
}

int shots(ClarityRig& r, const QString& dir) {
    for (std::uint32_t h = 0; h < amp::kHeadCount; ++h) {
        set(r, "voice", static_cast<int>(kFirstHeadVoice + h));
        for (std::uint32_t step = 0; step < heads::facts_of(h).channels && step < 2; ++step) {
            set(r, "channel", static_cast<int>(step));
            const QString file = QStringLiteral("%1/%2-ch%3.png").arg(dir).arg(h).arg(step + 1);
            CHECK(r.view.grabWindow().save(file));
        }
    }
    return 0;
}

int run() {
    ClarityRig r(2, {amp_plugin()});
    CHECK(r.open("mix", 1280, 720));
    r.show_panel(0);
    if (marked(r) != 0 || touched(r) != 0) return 1;
    const QString dir = qEnvironmentVariable("SONORA_HEAD_SHOTS");
    return dir.isEmpty() ? 0 : shots(r, dir);
}

}  // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    sonora::ui::register_types();
    if (run() != 0) return 1;
    std::printf("faceplate head channels: ok\n");
    return 0;
}
