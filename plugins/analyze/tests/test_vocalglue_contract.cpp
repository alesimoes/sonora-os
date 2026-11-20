// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Vocal Glue contract (ADR-0312/0313): seat features, the proposal, the
// harmony spec and both reports round-trip through JSON; the strict parsers
// refuse unknown keys, foreign plugins, a fourth bed cut, a boost on a bed
// track, a fifth voice and file names with a directory; the verdict bands
// follow the Seat table; the degree arithmetic lands on the scale; a
// low-confidence key is refused until confirmed; and the fakes run end to
// end without touching the lead.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/analyze/tone_search_fakes.h"
#include "sonora/analyze/vocal_glue.h"
#include "sonora/analyze/vocal_glue_fakes.h"
#include "sonora/analyze/vocal_glue_report.h"

using namespace sonora::analyze;

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++g_failures;
    }
}

std::string replace(std::string text, const std::string& from, const std::string& to) {
    const std::size_t at = text.find(from);
    if (at != std::string::npos) text.replace(at, from.size(), to);
    return text;
}

// Quarter steps: exact in float, so round trips compare exactly.
VocalSeatFeatures sample_features() {
    VocalSeatFeatures f;
    f.vocal_to_bed_lu = {2.5, true};
    f.level_iqr_lu = {2.25, true};
    f.masking_loss_db = {5.0, true};
    f.tonal_rms_db = {1.5, true};
    f.sibilance_db = {13.0, true};
    f.crest_db = {11.0, true};
    f.direct_to_reverb_db = {0.0, false};
    f.reverb_rt60_s = {0.75, true};
    f.ducking_db = {0.0, false};
    return f;
}

VocalGlueProposal sample_proposal() {
    VocalGlueProposal p;
    p.chain.steps.push_back({StepTarget::Track, "", "eq", {{"hpf_hz", 100.0}}, "", "", {}});
    p.chain.steps.push_back({StepTarget::Track, "", "deesser", {{"threshold_db", -24.0}}, "", "", {}});
    p.chain.steps.push_back({StepTarget::NewAux, "space", "reverb", {{"decay_s", 1.0}}, "", "", -12.0});
    p.chain.steps.push_back({StepTarget::Bus, "bus.instruments", "compressor", {{"ratio", 2.0}}, "", "", {}});
    p.bed_cuts.push_back({"track.2", 3000.0, -2.5, 1.5});
    p.bed_cuts.push_back({"track.5", 2500.0, -1.0, 1.0});
    p.chain.residuals = seat_residuals(sample_features(), VocalSeatTolerances{});
    return p;
}

std::string dump(const sonora::json::Value& v) {
    std::string out, err;
    sonora::json::write(v, out, err);
    return out;
}

bool parse_proposal_text(const std::string& text, VocalGlueProposal& p, std::string& err) {
    sonora::json::Value root;
    return tonematch_json::parse_root(text, root, "t", err) && parse_vocal_glue_proposal(root, p, err);
}

void test_seat_residuals() {
    const auto r = seat_residuals(sample_features(), VocalSeatTolerances{});
    check(r.size() == 7, "invalid fields are not judged");
    auto find = [&](const char* id) -> const FeatureResidual* {
        for (const auto& x : r)
            if (x.value == id) return &x;
        return nullptr;
    };
    check(find("vocal_to_bed_lu") && find("vocal_to_bed_lu")->verdict == Verdict::Green, "level 0.5 LU off: green");
    check(find("masking_loss_db") && find("masking_loss_db")->verdict == Verdict::Amber, "masking 5 dB: amber");
    check(find("sibilance_db") && find("sibilance_db")->verdict == Verdict::Red, "sibilance 13 dB: red");
    check(find("crest_db") && find("crest_db")->verdict == Verdict::Green, "crest 11 dB in 8..14: green");
    check(!find("ducking_db"), "unmeasured ducking skipped");
    VocalSeatTolerances bad;
    bad.crest_max_db = bad.crest_min_db;
    std::string err;
    check(!seat_tolerances_valid(bad, err), "an empty range is refused");
    check(seat_tolerances_valid(VocalSeatTolerances{}, err), "the defaults are valid");
}

void test_seat_features_json() {
    const std::string text = dump(seat_features_json(sample_features()));
    sonora::json::Value root;
    std::string err;
    VocalSeatFeatures back;
    check(tonematch_json::parse_root(text, root, "t", err) && parse_seat_features(root, back, err),
          "seat features parse");
    check(back.masking_loss_db.value == 5.0 && back.masking_loss_db.valid && !back.ducking_db.valid,
          "seat features round trip");
    sonora::json::Value bad;
    tonematch_json::parse_root(replace(text, "\"schema\"", "\"extra\":1,\"schema\""), bad, "t", err);
    check(!parse_seat_features(bad, back, err), "unknown key refused");
}

void test_proposal() {
    std::string err;
    const VocalGlueProposal p = sample_proposal();
    check(vocal_glue_proposal_valid(p, err), "sample proposal valid");
    const std::string text = dump(vocal_glue_proposal_json(p));
    VocalGlueProposal back;
    check(parse_proposal_text(text, back, err), "proposal parses");
    check(back.chain.steps.size() == 4 && back.bed_cuts.size() == 2 && back.bed_cuts[0].gain_db == -2.5 &&
              back.chain.steps[2].send_db && *back.chain.steps[2].send_db == -12.0,
          "proposal round trip");
    check(!parse_proposal_text(replace(text, "\"deesser\"", "\"amp\""), back, err), "foreign plugin refused");
    check(!parse_proposal_text(replace(text, "-2.5", "1.5"), back, err), "a boost on a bed track refused");
    check(!parse_proposal_text(replace(text, "-2.5", "-3.5"), back, err), "a cut over 3 dB refused");
    VocalGlueProposal four = p;
    four.bed_cuts.push_back({"track.7", 3000.0, -1.0, 1.0});
    four.bed_cuts.push_back({"track.8", 3000.0, -1.0, 1.0});
    check(!vocal_glue_proposal_valid(four, err), "a fourth bed cut refused");
    VocalGlueProposal twice = p;
    twice.bed_cuts[1].track_id = "track.2";
    check(!vocal_glue_proposal_valid(twice, err), "two cuts on one track refused");
}

void test_degrees() {
    const KeyEstimate c_major{0, ScaleMode::Major, 0.9};
    bool in = false;
    check(degree_shift_semitones(c_major, 60, 2, in) == 4 && in, "C + third above = E");
    check(degree_shift_semitones(c_major, 64, 2, in) == 3 && in, "E + third above = G (minor third)");
    check(degree_shift_semitones(c_major, 60, -5, in) == -8 && in, "C - sixth below = E below");
    check(degree_shift_semitones(c_major, 71, 2, in) == 3 && in, "B + third = D above, wraps the octave");
    check(degree_shift_semitones(c_major, 60, -7, in) == -12 && in, "octave down");
    check(degree_shift_semitones(c_major, 61, 2, in) == 0 && !in, "C# is out of C major: unison");
    const KeyEstimate a_minor{9, ScaleMode::Minor, 0.9};
    check(degree_shift_semitones(a_minor, 57, 2, in) == 3 && in, "A minor: A + third = C");
    // Every in-scale note of every key lands in the scale for every offset.
    bool all = true;
    for (int tonic = 0; tonic < 12; ++tonic)
        for (ScaleMode m : {ScaleMode::Major, ScaleMode::Minor})
            for (int note = 48; note < 72; ++note)
                for (int off = -kMaxDegreeOffset; off <= kMaxDegreeOffset; ++off) {
                    const KeyEstimate k{tonic, m, 1.0};
                    const int s = degree_shift_semitones(k, note, off, in);
                    if (!in) continue;
                    bool landed = false;
                    degree_shift_semitones(k, note + s, 0, landed);
                    all = all && landed && (off == 0) == (s == 0);
                }
    check(all, "every shifted in-scale note is in the scale");
}

HarmonySpec sample_spec() {
    HarmonySpec s;
    s.key = {2, ScaleMode::Major, 0.75};
    s.voices = harmony_preset(HarmonyPreset::ThirdAboveSixthBelow);
    s.voices[0].pan = 0.5;
    s.voices[1].pan = -0.5;
    return s;
}

void test_harmony_spec() {
    std::string err;
    HarmonySpec s = sample_spec();
    check(harmony_spec_valid(s, err), "default preset valid");
    check(s.voices.size() == 2 && s.voices[0].degree_offset == 2 && s.voices[1].degree_offset == -5,
          "default = third above, sixth below");
    const std::string text = dump(harmony_spec_json(s));
    HarmonySpec back;
    check(parse_harmony_spec_text(text, back, err), "harmony spec parses");
    check(back.key.tonic == 2 && back.key.confidence == 0.75 && back.voices.size() == 2 &&
              back.voices[1].degree_offset == -5 && back.voices[0].pan == 0.5 && back.seed == s.seed,
          "harmony spec round trip");
    check(!parse_harmony_spec_text(replace(text, "\"major\"", "\"dorian\""), back, err), "modes beyond MVP refused");
    check(!parse_harmony_spec_text(replace(text, "\"seed\"", "\"voice_model\":\"x\",\"seed\""), back, err),
          "unknown key refused");
    HarmonySpec five = s;
    for (int i = 0; i < 3; ++i) five.voices.push_back(HarmonyVoice{});
    check(!harmony_spec_valid(five, err), "a fifth voice refused");
    HarmonySpec low = s;
    low.key.confidence = 0.25;
    check(!harmony_render_allowed(low, err), "low confidence refused until confirmed");
    low.key_confirmed = true;
    check(harmony_render_allowed(low, err), "confirmed key allowed");
}

void test_reports() {
    std::string err, text;
    SeatReport sr;
    sr.track_id = "track.1";
    sr.region_start_s = 30.0;
    sr.region_end_s = 60.0;
    sr.evaluations = 120;
    sr.budget = 300;
    sr.before = sample_features();
    sr.after = sample_features();
    sr.proposal = sample_proposal();
    check(seat_report_to_json(sr, text, err), "seat report written");
    SeatReport sback;
    check(parse_seat_report(text, sback, err) && sback.evaluations == 120 && sback.proposal.bed_cuts.size() == 2,
          "seat report round trip");
    check(!parse_seat_report(replace(text, "vocalglue.seat", "tonematch"), sback, err), "wrong pass refused");
    SeatReport no_track = sr;
    no_track.track_id.clear();
    check(!seat_report_to_json(no_track, text, err), "a report without a track is not written");

    HarmonyReport hr;
    hr.spec = sample_spec();
    hr.files = {{"lead Harmony 1.wav", 2}, {"lead Harmony 2.wav", -5}};
    check(harmony_report_to_json(hr, text, err), "harmony report written");
    HarmonyReport hback;
    check(parse_harmony_report(text, hback, err) && hback.files.size() == 2 && hback.files[1].degree_offset == -5,
          "harmony report round trip");
    check(!parse_harmony_report(replace(text, "lead Harmony 1.wav", "../lead.wav"), hback, err),
          "a voice file with a directory refused");
    HarmonyReport one = hr;
    one.files.pop_back();
    check(!harmony_report_to_json(one, text, err), "one file per voice");
}

void test_fakes() {
    MonoBuffer vocal, bed;
    for (int i = 0; i < 4800; ++i) {
        vocal.samples.push_back(0.5f * float(std::sin(0.05 * i)));
        bed.samples.push_back(0.25f * float(std::sin(0.031 * i)));
    }
    FakeBedRenderer beds(vocal, bed);
    BedRenderRequest req{"/nonexistent/session", "track.1", {0.0, 0.1}};
    MonoBuffer v, b;
    std::string err;
    check(beds.render(req, v, b, err) && v.samples.size() == 4800, "fake bed renders");
    FakeSeatSearcher seat;
    RecordingProgress prog;
    SeatSearchRequest sreq;
    sreq.vocal = v;
    sreq.bed = b;
    SeatSearchResult sres;
    check(seat.search(sreq, prog, sres, err) && sres.evaluations == 1 && prog.calls == 1, "fake seat search");
    check(sres.before.vocal_to_bed_lu.valid && std::fabs(sres.before.vocal_to_bed_lu.value - 6.02) < 0.1,
          "vocal 6 dB over the bed");
    check(vocal_glue_proposal_valid(sres.proposal, err), "fake seat proposal valid");

    MonoBuffer lead;
    lead.samples.assign(4800, 0.5f);
    const std::vector<float> before = lead.samples;
    NoteSegmentation segs;
    segs.notes = {{0, 1000, true, 62.0}, {1000, 1200, false, 0.0}, {1200, 3000, true, 63.0}, {3000, 4800, true, 66.0}};
    FakeNoteSegmenter segmenter(segs);
    NoteSegmentation got;
    check(segmenter.segment(lead, got, err) && got.notes.size() == 4, "fake segmenter");
    NoteSegmentation overlap = segs;
    overlap.notes[1].start = 900;
    check(!segmentation_valid(overlap, err), "overlapping segments refused");

    sonora::pitch::FakePitchShifter shifter;
    FakeRenderProgress rp;
    FakeHarmonyRenderer harm;
    HarmonyRenderResult hres;
    const HarmonySpec spec = sample_spec();  // D major
    check(harm.render(lead, got, spec, shifter, rp, hres, err), "fake harmony renders");
    check(hres.voices.size() == 2 && hres.voices[0].samples.size() == 4800, "one buffer per voice, lead length");
    check(hres.out_of_scale_notes == 1, "D# is out of D major");
    check(shifter.calls().size() == 2 && shifter.calls()[0].spec.notes[0].cents == 400 &&
              shifter.calls()[0].spec.notes[0].gain_db == -12.0 && shifter.calls()[0].spec.notes[1].gain_db == -18.0 &&
              shifter.calls()[0].spec.notes[2].cents == 0,
          "D + third = F#; unvoiced and out of scale follow at -6 dB");
    check(lead.samples == before, "the lead is never written");
    HarmonySpec low = spec;
    low.key.confidence = 0.25;
    check(!harm.render(lead, got, low, shifter, rp, hres, err), "unconfirmed low-confidence key refused");
    rp.cancel_now = true;
    check(harm.render(lead, got, spec, shifter, rp, hres, err) && hres.cancelled && hres.voices.empty(),
          "cancel leaves no output");
}

}  // namespace

int main() {
    test_seat_residuals();
    test_seat_features_json();
    test_proposal();
    test_degrees();
    test_harmony_spec();
    test_reports();
    test_fakes();
    if (g_failures) {
        std::fprintf(stderr, "%d failure(s)\n", g_failures);
        return 1;
    }
    std::puts("analyze_vocalglue_contract: ok");
    return 0;
}
