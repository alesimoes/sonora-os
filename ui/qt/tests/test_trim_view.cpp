// SPDX-License-Identifier: GPL-3.0-or-later
//
// What the trim faceplate draws from a fake telemetry (ADR-0345): the bars
// and the excess as the frame carried them, a meter that was not published
// is not valid (no bar at zero), no frame is a view with no curves, the
// saturation warning comes from the history, and a plug-in with no trim
// layout gets none. The file button follows the file slot it is given.
#include <QVariantList>

#include "trim_rig.h"
#include "trim_role.h"
#include "trim_view.h"

using namespace sonora;
using namespace sonora::ui;

namespace {

TrimValueOf values(float range) {
    return [range](const api::PluginParam& p) { return p.key == "range" ? range : p.default_value; };
}

int bars_and_excess() {
    const api::PluginInfo p = trim_rig::plugin();
    std::vector<float> applied = trim_rig::flat(0.0f), excess = trim_rig::flat(1.0f);
    applied[3] = -2.5f;
    excess[5] = 4.0f;
    const api::PluginTelemetry f = trim_rig::frame(applied, excess, 0.1f, 0.8f);
    TrimInputs in;
    in.value_of = values(6.0f);
    in.frame = &f;
    const QVariantMap v = trim_view(p, in);
    CHECK(v.value("active").toBool() && v.value("live").toBool());
    CHECK(v.value("bars").toInt() == 24);
    const QVariantList a = v.value("applied").toList(), e = v.value("excess").toList();
    CHECK(a.size() == 24 && e.size() == 24);
    CHECK(a[3].toDouble() == -2.5 && e[5].toDouble() == 4.0);
    CHECK(v.value("range").toDouble() == 6.0 && v.value("rangeMax").toDouble() == 12.0);
    const QVariantMap m = v.value("meters").toMap();
    CHECK(m.value("in").toMap().value("valid").toBool());
    CHECK(m.value("in").toMap().value("value").toDouble() == -12.0);
    CHECK(!m.value("sat").toMap().value("lamp").toBool());          // 10 %: below the lamp
    CHECK(v.value("readout").toString() == "trim 0.8 dB");
    CHECK(!m.value("abComp").toMap().value("present").toBool());    // the fake has none
    return 0;
}

int unpublished_meter_is_not_zero() {
    const api::PluginInfo p = trim_rig::plugin();
    const api::PluginTelemetry f = trim_rig::frame(trim_rig::flat(0.0f), trim_rig::flat(0.0f), 0.0f, 0.0f, 0x3);
    TrimInputs in;
    in.value_of = values(6.0f);
    in.frame = &f;
    const QVariantMap m = trim_view(p, in).value("meters").toMap();
    CHECK(!m.value("sat").toMap().value("valid").toBool());
    CHECK(!m.value("sat").toMap().value("lamp").toBool());
    CHECK(!m.value("rms").toMap().value("valid").toBool());
    CHECK(trim_view(p, in).value("readout").toString().isEmpty());
    return 0;
}

int no_frame_draws_no_bars() {
    const api::PluginInfo p = trim_rig::plugin();
    TrimInputs in;
    in.value_of = values(6.0f);
    const QVariantMap v = trim_view(p, in);
    CHECK(v.value("active").toBool() && !v.value("live").toBool());
    CHECK(v.value("applied").toList().isEmpty() && v.value("excess").toList().isEmpty());
    CHECK(!v.value("meters").toMap().value("in").toMap().value("valid").toBool());
    return 0;
}

int sat_lamp() {
    const api::PluginInfo p = trim_rig::plugin();
    const api::PluginTelemetry f = trim_rig::frame(trim_rig::flat(0.0f), trim_rig::flat(0.0f), 0.5f);
    TrimInputs in;
    in.value_of = values(6.0f);
    in.frame = &f;
    CHECK(trim_view(p, in).value("meters").toMap().value("sat").toMap().value("lamp").toBool());
    return 0;
}

// ADR-0356 decision 4: a plug-in that declares no saturation meter (the
// Finisher) gets "at range N/24" counted from its applied curve and the
// Range in force; one that declares it keeps reading its own.
int sat_derived_from_the_applied_curve() {
    api::PluginInfo p = trim_rig::plugin();
    p.layout.trim.sat_meter.clear();
    std::vector<float> applied = trim_rig::flat(0.0f);
    for (int i = 0; i < 6; ++i) applied[static_cast<std::size_t>(i)] = i % 2 == 0 ? 4.0f : -4.0f;  // both signs
    applied[10] = 3.9f;                                                                              // not at the Range
    const api::PluginTelemetry f = trim_rig::frame(applied, trim_rig::flat(0.0f), 0.0f);
    TrimInputs in;
    in.value_of = values(4.0f);
    in.frame = &f;
    CHECK(trim_layout_usable(p));
    QVariantMap sat = trim_view(p, in).value("meters").toMap().value("sat").toMap();
    CHECK(sat.value("valid").toBool() && sat.value("count").toInt() == 6);
    CHECK(sat.value("text").toString() == "at range 6/24");
    CHECK(sat.value("lamp").toBool());  // 25 % of the bands: the lamp's share
    in.value_of = values(6.0f);          // a larger Range: nothing is pinned
    sat = trim_view(p, in).value("meters").toMap().value("sat").toMap();
    CHECK(sat.value("count").toInt() == 0 && !sat.value("lamp").toBool());
    in.frame = nullptr;                  // no frame: not valid, never a quiet zero
    CHECK(!trim_view(p, in).value("meters").toMap().value("sat").toMap().value("valid").toBool());
    return 0;
}

int warning_from_history() {
    const api::PluginInfo p = trim_rig::plugin();
    std::vector<float> applied = trim_rig::flat(0.0f);
    for (int i = 0; i < 5; ++i) applied[static_cast<std::size_t>(i)] = 6.0f;   // at the Range of 6 dB
    const api::PluginTelemetry f = trim_rig::frame(applied, trim_rig::flat(0.0f));
    TrimSatHistory h;
    TrimInputs in;
    in.value_of = values(6.0f);
    in.frame = &f;
    in.history = &h;
    CHECK(trim_push_history(p, in.value_of, f, h));
    CHECK(!trim_view(p, in).value("warning").toMap().value("on").toBool());   // one frame
    for (std::size_t i = 1; i < kTrimHistoryFrames; ++i) trim_push_history(p, in.value_of, f, h);
    const QVariantMap v = trim_view(p, in);
    CHECK(v.value("warning").toMap().value("on").toBool());
    CHECK(v.value("warning").toMap().value("text").toString().contains("5 of 24"));
    CHECK(v.value("warning").toMap().value("text").toString().contains("Raise Range"));   // 6 < 12
    CHECK(v.value("sustained").toList()[0].toBool() && !v.value("sustained").toList()[5].toBool());
    // A frame without the applied curve adds nothing.
    api::PluginTelemetry none;
    CHECK(!trim_push_history(p, in.value_of, none, h));
    return 0;
}

int not_a_trim_plugin() {
    api::PluginInfo p = trim_rig::plugin();
    p.layout.kind = static_cast<uint32_t>(api::PluginLayoutKind::None);
    CHECK(!trim_view(p, TrimInputs{}).value("active").toBool());
    p = trim_rig::plugin();
    p.layout.trim.applied_curve = "nowhere";       // names a curve it does not have
    CHECK(!trim_layout_usable(p));
    CHECK(!trim_view(p, TrimInputs{}).value("active").toBool());
    return 0;
}

// Match reads a Range of its own, up to 18 dB; a role picks its band only
// there, and not while Match band is Mix.
int match_mode_reads_its_own() {
    api::PluginInfo p = trim_rig::plugin();
    const auto add = [&](const char* key, std::vector<std::string> labels, float max) {
        api::PluginParam each;
        each.key = key;
        each.max = max;
        each.labels = std::move(labels);
        p.params.push_back(each);
    };
    add("mode", {"Adaptive", "Match"}, 1.0f);
    add("match_range", {}, 18.0f);
    add("match_band", {"Guitar", "Mix"}, 1.0f);
    add("role", {"None", "Guitar"}, 1.0f);
    float mode = 0.0f, band = 0.0f;
    TrimInputs in;
    in.value_of = [&](const api::PluginParam& each) {
        return each.key == "mode" ? mode : each.key == "match_band" ? band : each.key == "match_range" ? 12.0f : 3.0f;
    };
    QVariantMap v = trim_view(p, in);
    CHECK(v.value("range").toDouble() == 3.0 && !v.value("role").toMap().value("visible").toBool());
    mode = 1.0f;
    v = trim_view(p, in);
    CHECK(v.value("range").toDouble() == 12.0 && v.value("rangeMax").toDouble() == 18.0);
    CHECK(v.value("appliedLimit").toDouble() == 12.0 && trim_range_db(p, in.value_of) == 12.0);
    CHECK(v.value("role").toMap().value("visible").toBool());
    band = 1.0f;
    CHECK(!trim_view(p, in).value("role").toMap().value("visible").toBool());
    return 0;
}

int file_follows_the_slot() {
    const api::PluginInfo p = trim_rig::plugin();
    TrimInputs in;
    in.value_of = values(6.0f);
    CHECK(!trim_view(p, in).value("file").toMap().value("visible").toBool());
    const api::PluginFileSlotInfo slot = {"target", "Target curve", {"json"}, "/x/t.json"};
    in.file = &slot;
    in.file_busy = true;
    const QVariantMap f = trim_view(p, in).value("file").toMap();
    CHECK(f.value("visible").toBool() && f.value("busy").toBool());
    CHECK(f.value("slot").toString() == "target" && f.value("path").toString() == "/x/t.json");
    CHECK(f.value("extensions").toStringList() == QStringList{"json"});
    CHECK(f.value("base").toString() == "t.json" && f.value("error").toString().isEmpty());
    in.file_error = "not a usable target shape";
    CHECK(trim_view(p, in).value("file").toMap().value("error").toString() == "not a usable target shape");
    return 0;
}

// A loaded file is only heard when the choice named like the slot reads
// "File": the panel is told which parameter and step that is, and whether it
// is there now. A plug-in with no such choice has its file always in use.
int file_in_use_follows_the_choice() {
    api::PluginInfo p = trim_rig::plugin();
    TrimInputs in;
    in.value_of = values(6.0f);
    for (auto it = p.params.begin(); it != p.params.end();)
        it = it->key == "target" ? p.params.erase(it) : it + 1;
    QVariantMap f = trim_view(p, in).value("file").toMap();
    CHECK(f.value("selectKey").toString().isEmpty() && f.value("selected").toBool());

    api::PluginParam choice;
    choice.index = static_cast<uint32_t>(p.params.size());
    choice.key = "target";
    choice.name = "Target";
    choice.min = 0.0f;
    choice.max = 3.0f;
    choice.default_value = 0.0f;
    choice.steps = 4;
    choice.labels = {"Neutral", "Warm", "Open", "File"};
    p.params.push_back(choice);
    f = trim_view(p, in).value("file").toMap();
    CHECK(f.value("selectKey").toString() == "target" && f.value("selectStep").toInt() == 3);
    CHECK(!f.value("selected").toBool());
    in.value_of = [](const api::PluginParam& each) { return each.key == "target" ? 3.0f : each.default_value; };
    CHECK(trim_view(p, in).value("file").toMap().value("selected").toBool());
    return 0;
}

// The role in force, and the one the track's name suggests while none is.
int role_and_its_suggestion() {
    api::PluginInfo p = trim_rig::plugin();
    TrimInputs in;
    in.value_of = values(6.0f);
    in.track_name = "Caixa 01";
    CHECK(!trim_view(p, in).value("role").toMap().value("visible").toBool());
    CHECK(!trim_view(p, in).value("levelMatched").toBool());
    api::PluginParam role;
    role.index = static_cast<uint32_t>(p.params.size());
    role.key = "role";
    role.name = "Role";
    role.min = 0.0f;
    role.max = 3.0f;
    role.steps = 4;
    role.labels = {"None", "Guitar", "Kick", "Snare"};
    p.params.push_back(role);
    QVariantMap r = trim_view(p, in).value("role").toMap();
    CHECK(r.value("visible").toBool() && r.value("step").toInt() == 0 && r.value("suggested").toInt() == 3);
    CHECK(r.value("suggestedName").toString() == "Snare");
    in.value_of = [](const api::PluginParam& each) { return each.key == "role" ? 2.0f : each.default_value; };
    r = trim_view(p, in).value("role").toMap();
    CHECK(r.value("step").toInt() == 2 && r.value("suggested").toInt() == -1);  // chosen: nothing to offer
    const std::vector<std::string>& labels = role.labels;
    CHECK(trim_role_for("KICK_in", labels) == 2 && trim_role_for("Gtr L", labels) == 1);
    CHECK(trim_role_for("Audio 7", labels) == -1 && trim_role_for("Kicker", labels) == -1);
    CHECK(trim_role_for("Kick + Snare", labels) == -1);  // two roles: no guess
    CHECK(trim_role_for("Bass", labels) == -1);          // a role this plug-in has not
    return 0;
}

// A reference of the wrong band is said, and only then.
int reference_cover() {
    api::PluginInfo p = trim_rig::plugin();
    api::PluginMeterInfo low = p.meters[0];
    low.id = "ref_low";
    low.slot = 4;
    api::PluginMeterInfo high = low;
    high.id = "ref_high";
    high.slot = 5;
    p.meters.push_back(low);
    p.meters.push_back(high);
    api::PluginTelemetry f = trim_rig::frame(trim_rig::flat(0.0f), trim_rig::flat(0.0f), 0.0f, 0.0f, 0x3F);
    TrimInputs in;
    in.value_of = values(6.0f);
    in.frame = &f;
    f.meters = {-12.0f, -12.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    CHECK(trim_view(p, in).value("coverText").toString().isEmpty());
    f.meters[4] = 80.0f;
    f.meters[5] = 1000.0f;
    CHECK(trim_view(p, in).value("coverText").toString().contains("80 Hz to 1.0 kHz"));
    f.meters[4] = 1000.0f;
    CHECK(trim_view(p, in).value("coverText").toString().contains("Match stays flat"));
    CHECK(trim_view(trim_rig::plugin(), in).value("coverText").toString().isEmpty());
    return 0;
}

}  // namespace

int main() {
    if (int r = bars_and_excess()) return r;
    if (int r = unpublished_meter_is_not_zero()) return r;
    if (int r = no_frame_draws_no_bars()) return r;
    if (int r = sat_lamp()) return r;
    if (int r = sat_derived_from_the_applied_curve()) return r;
    if (int r = warning_from_history()) return r;
    if (int r = not_a_trim_plugin()) return r;
    if (int r = match_mode_reads_its_own() || file_follows_the_slot()) return r;
    if (int r = file_in_use_follows_the_choice()) return r;
    if (int r = role_and_its_suggestion()) return r;
    if (int r = reference_cover()) return r;
    return 0;
}
