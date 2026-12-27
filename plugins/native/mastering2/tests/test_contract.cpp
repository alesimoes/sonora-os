// SPDX-License-Identifier: GPL-3.0-or-later
//
// The contract of ADR-0389: the parameter table, the stage seam and the
// profile's text. The seam runs on fakes, so what is proved is the seam.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <set>
#include <string>

#include "fake_console.h"
#include "m2_test.h"
#include "routes.h"
#include "sonora/mastering2/profile.h"
#include "sonora/native/files.h"
#include "sonora/native/mastering2.h"

using namespace m2_test;
using namespace sonora::native;
namespace m2 = sonora::native::mastering2;

namespace {

void table() {
    const Descriptor& d = m2::console_descriptor();
    CHECK(std::strcmp(d.id, "org.sonora.mastering2") == 0, "%s", d.id);
    CHECK(d.param_count == m2::kRouteBase + m2::kRouteCount, "%u", d.param_count);
    const struct {
        std::uint32_t index;
        const char* id;
    } fixed[] = {{m2::kBypass, "bypass"},          {m2::kQuality, "quality"},
                 {m2::kMacroBass, "m_bass"},       {m2::kMacroLoud, "m_loud"},
                 {m2::kDestination, "destination"}, {m2::kTargetLufs, "target_lufs"},
                 {m2::kCeilingDbtp, "ceiling_dbtp"}, {m2::kDither, "dither"},
                 {m2::kAb, "ab"},                  {m2::kDelta, "delta"},
                 {m2::kCheck, "check"},            {m2::stage_on(0), "s01_on"},
                 {m2::stage_manual(13), "s14_manual"}, {m2::kGlueAuto, "s07_auto"},
                 {m2::kRouteBase, "s01_trim"}};
    for (const auto& f : fixed) CHECK(std::strcmp(d.params[f.index].id, f.id) == 0, "%s", d.params[f.index].id);

    std::set<std::string> ids;
    for (std::uint32_t i = 0; i < d.param_count; ++i) {
        const ParamInfo& p = d.params[i];
        CHECK(ids.insert(p.id).second, "'%s' twice", p.id);
        CHECK(p.min < p.max && p.def >= p.min && p.def <= p.max, "'%s' default %g", p.id, double(p.def));
        // One latency per quality: nothing else may ask for a re-activation.
        CHECK(p.reconfigures == (i == m2::kQuality), "'%s'", p.id);
        CHECK(p.unit != Unit::Choice || (p.choices != nullptr && p.choice_count > 1), "'%s'", p.id);
    }
    // Every parameter but bypass has its place on the panel.
    const UiHints& ui = m2::console_hints();
    CHECK(ui.param_count == d.param_count - 1, "%u hints", ui.param_count);
    for (std::uint32_t i = 0; i < ui.param_count; ++i) {
        CHECK(ids.count(ui.params[i].id) == 1 && ui.params[i].section != nullptr, "hint %u", i);
    }
    // And every stage has a processor, or is one of the two that measure.
    for (std::uint32_t s = 0; s < m2::kStages; ++s) {
        const bool measures = s == m2::kStageAnalysis || s == m2::kStageOutput;
        CHECK((m2::make_stage_processor(s) == nullptr) == measures, "stage %u", s + 1);
    }
}

void seam_latency_and_alignment() {
    for (const double fs : {44100.0, 48000.0, 88200.0, 96000.0}) {
        FakeConsole on, off, odd;
        CHECK(on.prepare(fs, 64) && off.prepare(fs, 64) && odd.prepare(fs, 64));
        for (std::uint32_t s = 0; s < m2::kStages; ++s) {
            on.stages[s].set_on(true, true);
            odd.stages[s].set_on(s % 2 == 1, true);
        }
        const std::uint32_t lat = on.latency();
        CHECK(lat > 0 && lat == off.latency() && lat == odd.latency());
        const Chans x = noise(64 * 200, 0.5, 11u);
        Chans a = x, b = x, c = x;
        on.run(a, 64, [](std::size_t) {});
        off.run(b, 64, [](std::size_t) {});
        odd.run(c, 64, [](std::size_t) {});
        // Unity-gain delays: whatever is bypassed, the same samples come out.
        CHECK(max_diff(a, x, lat) == 0.0, "all on at %g Hz", fs);
        CHECK(max_diff(b, x, lat) == 0.0, "all off at %g Hz", fs);
        CHECK(max_diff(c, x, lat) == 0.0, "every other at %g Hz", fs);
    }
}

// Switching while it plays: no gap, no shift, and no step larger than the
// signal's own and the fade's.
void seam_switch_while_playing() {
    FakeConsole con;
    CHECK(con.prepare(48000.0, 64));
    m2::Stage& st = con.stages[m2::kStageGlue];
    st.set(kFakeGain, -6.0f, true);
    const std::size_t n = 64 * 1500;
    Chans x = zeros(n);
    for (std::size_t i = 0; i < n; ++i) x[0][i] = x[1][i] = static_cast<float>(0.5 * std::sin(2.0 * kPi * 100.0 * i / 48000.0));
    const Chans in = x;
    con.run(x, 64, [&](std::size_t at) {
        if (at == 64 * 300) st.set_on(true, false);
        if (at == 64 * 900) st.set_on(false, false);
    });
    double step = 0.0;
    for (std::size_t i = 1; i < n; ++i) step = std::max(step, std::fabs(double(x[0][i]) - x[0][i - 1]));
    // 100 Hz at 0.5 moves 0.0065 a sample; the 480-sample fade adds 0.0006.
    CHECK(step < 0.0075, "step %g", step);
    const std::uint32_t lat = con.latency();
    CHECK(max_diff(x, in, lat, 0, 64 * 290) == 0.0, "before the switch");
    CHECK(max_diff(x, in, lat, 64 * 950, n - lat) == 0.0, "after it is off again");
    Chans half = in;
    for (auto& c : half)
        for (float& v : c) v = static_cast<float>(v * std::pow(10.0, -6.0 / 20.0));
    CHECK(max_diff(x, half, lat, 64 * 500, 64 * 890) < 1e-6, "while it is on");
    CHECK(!st.running(), "a bypassed stage still runs its processor");
}

void seam_level_match() {
    FakeConsole con;
    CHECK(con.prepare(48000.0, 128));
    m2::Stage& st = con.stages[m2::kStageGlue];
    st.set(kFakeGain, -8.0f, true);
    st.set_level_match(true);
    st.set_on(true, true);
    Chans x = noise(128 * 1500, 0.3, 5u);
    con.run(x, 128, [](std::size_t) {});
    CHECK(std::fabs(st.meter().change_db) < 0.1f, "matched stage changes the level by %g dB",
          double(st.meter().change_db));
    st.set_level_match(false);
    x = noise(128 * 1500, 0.3, 6u);
    con.run(x, 128, [](std::size_t) {});
    CHECK(std::fabs(st.meter().change_db + 8.0f) < 0.1f, "unmatched: %g dB", double(st.meter().change_db));
}

void profile_text() {
    m2::Profile p;
    CHECK(m2::write_profile(p).empty(), "nothing learned must leave the state without data");
    p.measured = true;
    p.integrated_lufs = -13.25;
    p.true_peak_dbtp = -0.5;
    p.has_corridor = true;
    for (std::uint32_t i = 0; i < m2::kCorridorBands; ++i) p.corridor_db[i] = 0.5 * i - 2.0;
    p.kick_hz = 62.5;
    p.resonances.push_back({9200.0, 4.75});
    p.reasons.push_back({m2::kStageLowEnd, "low_end_uneven", {85.0, 4.75, 3.0}});
    p.reasons.push_back({m2::kStageClip, "nothing_to_do", {}});
    const std::string text = m2::write_profile(p);
    m2::Profile q;
    std::string error;
    CHECK(m2::read_profile(text, q, error), "%s", error.c_str());
    CHECK(m2::write_profile(q) == text, "round trip");
    CHECK(q.reasons.size() == 2 && q.reasons[0].stage == m2::kStageLowEnd && q.reasons[0].figures[1] == 4.75);
    CHECK(q.resonances.size() == 1 && q.corridor_db[7] == 1.5 && q.kick_hz == 62.5);

    // A bad text is refused with a reason and changes nothing.
    for (const char* bad : {"{", "{\"schema\": 2}", "{\"schema\": 1}", "[]"}) {
        error.clear();
        CHECK(!m2::read_profile(bad, q, error) && !error.empty(), "'%s'", bad);
        CHECK(m2::write_profile(q) == text, "'%s' changed the profile", bad);
    }
    CHECK(m2::read_profile("", q, error) && !q.measured, "empty text clears it");
}

// The slot the plug-in formats and the session carry (ADR-0389 section 4).
void profile_file() {
    const std::string name = "sonora_m2_profile_" + std::to_string(std::random_device{}()) + ".json";
    const std::string path = (std::filesystem::temp_directory_path() / name).string(), other = path + ".bad";
    m2::Profile p;
    p.measured = true;
    p.kick_hz = 62.5;
    std::ofstream(path, std::ios::binary) << m2::write_profile(p);
    std::ofstream(other, std::ios::binary) << "not a profile";
    auto console = make_mastering2();
    FileSlots* files = console->files();
    std::string error;
    CHECK(files != nullptr && files->slot_count() == 1 && std::strcmp(files->slot(0).id, "profile") == 0);
    CHECK(files->load(0, path, error) && files->path(0) == path, "%s", error.c_str());
    CHECK(console->state_data()->save_data() == m2::write_profile(p), "the file is what was learned");
    CHECK(!files->load(0, other, error) && !error.empty() && files->path(0) == path, "a bad file changes nothing");
    CHECK(!files->load(0, path + ".missing", error) && files->path(0) == path, "nor does a missing one");
    CHECK(files->load(0, "", error) && files->path(0).empty() && console->state_data()->save_data().empty(), "cleared");
    std::remove(path.c_str());
    std::remove(other.c_str());
}

}  // namespace

int main() {
    table();
    seam_latency_and_alignment();
    seam_switch_while_playing();
    seam_level_match();
    profile_text();
    profile_file();
    return finish("mastering2 contract");
}
