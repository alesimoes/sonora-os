// SPDX-License-Identifier: GPL-3.0-or-later
//
// What a real session's manifest carries into Mix Balance (ADR-0315 §1): a
// fader pulled to the floor, roles read from the names engineers give their
// tracks, and the lead vocal those names find. Regressions from a review on
// a real 34-track mix, where a strip at -140 dB failed the whole run and every
// track arrived as "other", so no leader was found and the lead vocal was cut
// to unmask its own backing vocals.
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "commands.h"
#include "mb_manifest.h"
#include "mixbalance_synth.h"
#include "sonora/analyze/mix_balance_report.h"

using namespace sonora::analyze;
using namespace sonora::analyze::mixbalance;
using namespace sonora::analyze::test;
namespace app = sonora::analyze::app;

namespace {

std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

void roles_from_names() {
    const struct {
        const char* name;
        const char* role;
    } cases[] = {
        {"Voz", "vocal"},          {"Voz 2", "vocal"},         {"voz5", "vocal"},     {"Lead Vox", "vocal"},
        {"BaixoL", "bass"},        {"Bass DI", "bass"},        {"BMB.dup1", "kick"},  {"Kick In", "kick"},
        {"Bass Drum", "kick"},     {"CX", "snare"},            {"CXVerb", "snare"},   {"Snare Top", "snare"},
        {"Guit R 2.dup1", "guitar"}, {"Lead Guitar", "guitar"}, {"Guitar Solo", "guitar"},
        {"Teclado2.dup1.L", "keys"}, {"Piano", "keys"},        {"T1", "other"},       {"OVERS", "cymbals"},
        {"Tom 1", "toms"},         {"OH L", "cymbals"},        {"Hi-Hat", "cymbals"}, {"Pratos", "cymbals"},
        {"Audio 3", "other"},      {"", "other"},
    };
    for (const auto& c : cases)
        check(role_from_name(c.name) == c.role,
              std::string("'") + c.name + "' reads as " + c.role + ", not " + role_from_name(c.name));
}

void manifest_fields() {
    Manifest m;
    std::string err;
    check(parse_manifest("{\"tracks\": [{\"id\": \"1\", \"file\": \"a.wav\", \"name\": \"CH\", \"gain_db\": -144.0}]}", m, err),
          "a fader at the floor is accepted: " + err);
    check(!parse_manifest("{\"tracks\": [{\"id\": \"1\", \"file\": \"a.wav\", \"gain_db\": 60.0}]}", m, err),
          "a gain far above any fader is still refused");
    check(parse_manifest("{\"tracks\": [{\"id\": \"1\", \"file\": \"a.wav\", \"name\": \"Voz 2\", \"role\": \"other\"},"
                         " {\"id\": \"2\", \"file\": \"b.wav\", \"name\": \"Voz\", \"role\": \"bass\"}]}",
                         m, err),
          "roles parse: " + err);
    check(m.tracks.size() == 2 && m.tracks[0].role == "vocal", "'other' is read from the name");
    check(m.tracks.size() == 2 && m.tracks[1].role == "bass", "a role the operator gave is kept");
    check(m.roles_from_names, "the manifest says a role came from a name");
}

MonoBuffer scaled(MonoBuffer b, double db) {
    for (float& s : b.samples) s *= float(std::pow(10.0, db / 20.0));
    return b;
}

// The four disjoint sources, named as a band names them; a second, quieter
// vocal; and a strip whose fader is at -140 dB.
void command_on_named_tracks(const std::string& dir) {
    std::vector<MixTrackInput> t = standard_tracks({});
    MonoBuffer backing = scaled(t[2].audio, -8.0);
    const char* names[] = {"BaixoL", "Teclado", "Voz", "Pratos"};
    std::string m = "{\"tracks\": [";
    for (std::size_t i = 0; i < t.size(); ++i) {
        check(write_wav(dir + "/" + t[i].track_id + ".wav", t[i].audio), "wav written");
        m += std::string(i ? ", " : "") + "{\"id\": \"" + t[i].track_id + "\", \"file\": \"" + t[i].track_id +
             ".wav\", \"name\": \"" + names[i] + "\", \"role\": \"other\"}";
    }
    check(write_wav(dir + "/backing.wav", backing), "wav written");
    check(write_wav(dir + "/off.wav", t[0].audio), "wav written");
    m += ", {\"id\": \"backing\", \"file\": \"backing.wav\", \"name\": \"Voz 2\", \"role\": \"other\"}";
    m += ", {\"id\": \"off\", \"file\": \"off.wav\", \"name\": \"Guit R.dup1\", \"gain_db\": -140.0}]}";
    std::ofstream(dir + "/manifest.json", std::ios::binary | std::ios::trunc) << m;

    const std::atomic<bool> go{false};
    const std::string out = dir + "/report.json";
    const int rc = app::run_mixbalance_command({"--tracks", dir + "/manifest.json", "--target", "flat", "--out", out}, go);
    check(rc == 0, "a manifest with a strip at -140 dB runs (was refused, exit 1): exit " + std::to_string(rc));
    MixBalanceReport r;
    std::string err;
    if (rc != 0 || !parse_mix_balance_report(slurp(out), MixLimits{}, r, err)) {
        check(false, "the report parses: " + err);
        return;
    }
    check(r.proposal.leader == "lead", "the louder vocal by name is the leader, not none: '" + r.proposal.leader + "'");
    check(r.message.find("roles from track names") != std::string::npos, "the report says where roles came from: " + r.message);
    for (const auto& tc : r.proposal.tracks) {
        check(tc.track_id != "off", "the strip at -140 dB gets no insert");
        check(tc.track_id != "lead", "the lead vocal is never cut");
    }
}

}  // namespace

int main() {
    ::setenv("SONORA_MIX_TARGETS", MIXBALANCE_TARGETS, 1);
    ::setenv("SONORA_DSP_QUICK", "1", 1);
    roles_from_names();
    manifest_fields();
    command_on_named_tracks(scratch_dir("mixbalance_manifest"));
    if (failures() == 0) std::puts("test_analyze_mixbalance_manifest: ok");
    return failures() == 0 ? 0 : 1;
}
