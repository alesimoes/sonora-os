// SPDX-License-Identifier: GPL-3.0-or-later
//
// The vocal pitch editor end to end, with nothing faked (ADR-0360): a sung
// phrase on disk -> common/pitch's analysis -> notes corrected to the
// nearest semitone -> the `tune` verb of sample.edit (pYIN, marks, target
// contour, LP-PSOLA) -> a new file and its sidecar -> undo and redo -> a
// second edit read from the original -> a trim, and an edit of the trimmed
// region. Checked: the corrected notes' pitch in the rendered file, no click
// at any note boundary, and the take byte-identical throughout.
//
// SONORA_TUNE_E2E_WAV=<mono or multichannel 48 kHz wav> runs the same path on
// that file instead and prints notes, cents before and after, boundary
// clicks and render time; it is how a real take is tried, never part of CI.
// Built from engine/pitch/pitch.cmake.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "sonora/closed_take.h"
#include "sonora/model/operations.h"
#include "sonora/pitch/analysis.h"
#include "sonora/pitch/target_contour.h"
#include "sonora/pitch/tune_sidecar.h"
#include "sonora/sample_edit.h"
#include "sonora/session.h"
#include "sonora/wav_reader.h"
#include "sonora/wav_writer.h"
#include "voice_synth.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

using namespace sonora;
namespace fs = std::filesystem;

constexpr uint32_t kRate = 48000;
constexpr model::Frames kAt = 48000;  // the region's timeline position

struct Rig {
    SessionConfig cfg;
    std::unique_ptr<Session> session;
    std::unique_ptr<model::Document> doc;
    model::Id playlist = 0, region = 0, take_id = 0;
    std::string take;  // full path
};

std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), {});
}

// The take is `mono` on every channel of the track; one region plays it all.
bool make_rig(Rig& r, const std::string& dir, const std::vector<float>& mono) {
    fs::remove_all(dir);
    r.cfg.dir = dir;
    r.cfg.track_count = 1;
    r.cfg.ring_seconds = 0.01;
    r.cfg.format = WavWriter::Format::Float32;
    r.session = std::make_unique<Session>(r.cfg);
    if (!r.session->create_dirs()) return false;
    r.doc = std::make_unique<model::Document>(engine_document(*r.session));
    if (r.doc->current().settings.sample_rate != kRate) return false;
    const model::TrackEdit& t = *r.doc->current().edit->tracks[0];
    r.take = dir + "/Audio Files/take.wav";
    {
        WavWriter w;
        if (!w.open(r.take, kRate, t.channels, WavWriter::Format::Float32, 0)) return false;
        std::vector<float> inter(mono.size() * t.channels);
        for (std::size_t i = 0; i < mono.size(); ++i) {
            for (std::uint16_t c = 0; c < t.channels; ++c) inter[i * t.channels + c] = mono[i];
        }
        if (!w.write(inter.data(), mono.size()) || !w.close()) return false;
    }
    std::string err;
    model::ReplicationUpdate u;
    model::AddSource add;
    add.source.id = r.doc->current().next_id;
    add.source.path = "Audio Files/take.wav";
    add.source.channels = t.channels;
    add.source.length = static_cast<model::Frames>(mono.size());
    add.source.format = model::AudioFormat::Float32;
    r.take_id = add.source.id;
    if (!r.doc->apply(add, u, err)) return false;
    model::PlaceRegion p;
    p.playlist = r.playlist = t.active_playlist;
    p.region.id = r.region = r.doc->current().next_id;
    p.region.name = "vox";
    p.region.position = kAt;
    p.region.length = static_cast<model::Frames>(mono.size());
    for (std::uint16_t c = 0; c < t.channels; ++c) p.region.channels.push_back({r.take_id, c});
    return r.doc->apply(p, u, err);
}

const model::Region* region_of(const Rig& r) {
    for (const auto& t : r.doc->current().edit->tracks) {
        for (const auto& p : t->playlists) {
            for (const model::Region& g : p->regions) {
                if (g.id == r.region) return &g;
            }
        }
    }
    return nullptr;
}

const model::Source* source_of(const Rig& r) {
    const model::Region* g = region_of(r);
    return g == nullptr ? nullptr : r.doc->current().sources->find(g->channels[0].source);
}

bool read_mono(const std::string& path, model::Frames from, model::Frames n, std::vector<float>& out) {
    WavReader rd;
    std::string why;
    if (!rd.open(path, why)) return false;
    std::vector<float> inter(static_cast<std::size_t>(n) * rd.channels());
    if (rd.read(from, n, inter.data()) != n) return false;
    out.assign(static_cast<std::size_t>(n), 0.0f);
    for (std::size_t i = 0; i < out.size(); ++i) {
        for (int c = 0; c < rd.channels(); ++c) out[i] += inter[i * rd.channels() + c] / float(rd.channels());
    }
    return true;
}

// What the region plays now, from whatever file it names.
bool region_audio(const Rig& r, std::vector<float>& out) {
    const model::Region* g = region_of(r);
    const model::Source* s = source_of(r);
    return g != nullptr && s != nullptr &&
           read_mono(r.cfg.dir + "/" + s->path, g->source_offset, g->length, out);
}

// What the editor analyses (ui_pitch::resolve_take): the original, at the
// frames the region plays, whether or not it is a tuned copy.
bool original_audio(const Rig& r, std::vector<float>& out) {
    const model::Region* g = region_of(r);
    const model::Source* s = source_of(r);
    if (g == nullptr || s == nullptr) return false;
    pitch::TuneSidecar sc;
    std::string why;
    const std::string text = slurp(r.cfg.dir + "/" + pitch::tune_sidecar_name(s->path));
    if (text.empty()) return read_mono(r.cfg.dir + "/" + s->path, g->source_offset, g->length, out);
    if (!pitch::read_tune_sidecar(text, sc, why)) return false;
    return read_mono(r.cfg.dir + "/" + sc.original_path,
                     static_cast<model::Frames>(sc.original_start) + g->source_offset, g->length, out);
}

bool analyse(const std::vector<float>& mono, pitch::VoiceAnalysis& a) {
    std::string why;
    if (pitch::analyse_voice(mono, kRate, pitch::AnalysisConfig{}, a, why)) return true;
    std::fprintf(stderr, "analysis: %s\n", why.c_str());
    return false;
}

// Every note to its nearest semitone, the editor's defaults otherwise.
api::TuneSpec corrected(const pitch::VoiceAnalysis& a) {
    api::TuneSpec spec;
    for (const pitch::VoiceNote& n : a.notes) {
        api::TuneNote t;
        t.start = n.start;
        t.end = n.end;
        t.target_cents = static_cast<int32_t>(std::lround(n.median_cents / 100.0) * 100);
        spec.notes.push_back(t);
    }
    return spec;
}

double seconds_of_tune = 0.0;

bool tune(Rig& r, const api::TuneSpec& spec, std::string& err) {
    const model::Region* g = region_of(r);
    if (g == nullptr) return false;
    const std::string line = "tune " + std::to_string(r.region) + " " + std::to_string(g->position) +
                             " " + std::to_string(g->end()) + " all " + api::format_tune_param(spec);
    SampleEditRequest rq;
    if (!parse_sample_edit(line, rq, err)) return false;
    std::vector<model::ReplicationUpdate> updates;
    const auto t0 = std::chrono::steady_clock::now();
    const bool ok = sample_edit(*r.doc, *r.session, r.cfg.dir, rq, updates, err);
    seconds_of_tune = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return ok && updates.size() == 1;
}

double median(std::vector<double> v) {
    if (v.empty()) return NAN;
    std::nth_element(v.begin(), v.begin() + long(v.size() / 2), v.end());
    return v[v.size() / 2];
}

// The output's pitch over a note's steady part: the median voiced frame.
double sung_cents(const pitch::VoiceAnalysis& out, const pitch::VoiceNote& n) {
    std::vector<double> c;
    const std::size_t hop = out.contour.hop;
    for (std::size_t i = n.attack_end / hop; i <= n.release_start / hop && i < out.contour.frames.size(); ++i) {
        if (out.contour.frames[i].voiced) c.push_back(out.contour.frames[i].cents);
    }
    return median(c);
}

// Over a note's steady part: the target contour against the note's target
// (what the edit asked for), and the output against the input plus the
// planned shift (what the render missed of it). Diagnostics for a real take.
void aim_and_miss(const pitch::VoiceAnalysis& in, const pitch::VoiceAnalysis& out,
                  const pitch::TargetContour& tc, const pitch::VoiceNote& n, double target,
                  double& aim, double& miss) {
    std::vector<double> a, m;
    const std::size_t hop = in.contour.hop;
    for (std::size_t i = n.attack_end / hop; i <= n.release_start / hop; ++i) {
        if (i >= tc.target_cents.size() || i >= out.contour.frames.size() || i >= in.contour.frames.size()) break;
        if (!in.contour.frames[i].voiced) continue;
        a.push_back(tc.target_cents[i] - target);
        if (!out.contour.frames[i].voiced) continue;
        m.push_back(out.contour.frames[i].cents - in.contour.frames[i].cents -
                    (tc.target_cents[i] - tc.source_cents[i]));
    }
    aim = median(a);
    miss = median(m);
}

// A click is a break in the waveform's curvature the input does not have:
// the worst second difference within 20 ms of each note edge, against the
// input's there. Returns the worst ratio and counts edges over `bar`.
double worst_edge(const std::vector<float>& in, const std::vector<float>& out,
                  const pitch::VoiceAnalysis& a, double bar, int& over) {
    double worst = 0.0;
    over = 0;
    for (const pitch::VoiceNote& n : a.notes) {
        for (const std::size_t edge : {n.start, n.end}) {
            const double t = double(edge) / kRate;
            const double a_in = voicesynth::sharpest(in, kRate, t - 0.02, t + 0.02);
            const double a_out = voicesynth::sharpest(out, kRate, t - 0.02, t + 0.02);
            const double ratio = a_out / std::max(a_in, 1e-4);
            worst = std::max(worst, ratio);
            over += ratio > bar ? 1 : 0;
        }
    }
    return worst;
}

// Five sung notes off pitch by 28 to 45 cents, legato, with vibrato; the
// last one short (130 ms), where a landing has the fewest cycles to hide in.
std::vector<float> sung_phrase() {
    struct N {
        double from, len, cents;
    };
    static const N notes[] = {{0.25, 0.5, -1200 + 35}, {0.75, 0.5, -900 - 40}, {1.25, 0.5, -700 + 28},
                              {1.75, 0.5, -500 - 30},  {2.25, 0.13, -200 + 45}};
    const auto f0 = [](double t) {
        double c = notes[0].cents;
        for (std::size_t k = 1; k < std::size(notes); ++k) {
            const double glide = (t - notes[k].from + 0.03) / 0.06;
            if (glide >= 1.0) c = notes[k].cents;
            else if (glide > 0.0) c = notes[k - 1].cents + (notes[k].cents - notes[k - 1].cents) * (0.5 - 0.5 * std::cos(voicesynth::kPi * glide));
        }
        c += 20.0 * std::sin(2.0 * voicesynth::kPi * 5.5 * t);
        return 440.0 * std::exp2(c / 1200.0);
    };
    return voicesynth::sing(2.7, kRate, f0, voicesynth::note_level(0.25, 2.38, 0.03),
                            voicesynth::vowel_a()).samples;
}

struct Report {
    std::size_t notes = 0;
    double worst_before = 0.0, worst_after = 0.0, mean_after = 0.0, edge_ratio = 0.0;
    int clicks = 0;
};

// Corrects every note of what the region plays now and measures the result
// against the targets on the same notes.
bool correct_and_measure(Rig& r, Report& rep, bool print) {
    std::vector<float> in, out;
    pitch::VoiceAnalysis a, b;
    std::string err;
    if (!original_audio(r, in) || !analyse(in, a)) return false;
    const api::TuneSpec spec = corrected(a);
    if (!tune(r, spec, err)) {
        std::fprintf(stderr, "tune refused: %s\n", err.c_str());
        return false;
    }
    if (!region_audio(r, out) || out.size() != in.size() || !analyse(out, b)) return false;
    rep = Report{};
    rep.notes = a.notes.size();
    pitch::TargetContour tc;
    if (print && !pitch::target_contour(a, spec, tc, err)) return false;
    double sum = 0.0;
    std::size_t counted = 0;
    for (std::size_t i = 0; i < a.notes.size(); ++i) {
        const pitch::VoiceNote& n = a.notes[i];
        const double target = spec.notes[i].target_cents;
        const double before = sung_cents(a, n) - target, after = sung_cents(b, n) - target;
        if (print) {
            double aim = 0.0, miss = 0.0;
            aim_and_miss(a, b, tc, n, target, aim, miss);
            std::printf("  note %3zu  %6.3f s  %4.0f ms  target %6.0f  before %+6.1f  after %+6.1f"
                        "  aim %+6.1f  render miss %+6.1f\n",
                        i + 1, double(n.start) / kRate, 1000.0 * double(n.end - n.start) / kRate, target,
                        before, after, aim, miss);
        }
        if (std::isnan(before) || std::isnan(after)) continue;
        rep.worst_before = std::max(rep.worst_before, std::fabs(before));
        rep.worst_after = std::max(rep.worst_after, std::fabs(after));
        sum += std::fabs(after);
        ++counted;
    }
    rep.mean_after = counted == 0 ? NAN : sum / double(counted);
    rep.edge_ratio = worst_edge(in, out, a, 2.0, rep.clicks);
    return true;
}

int test_synthetic_phrase() {
    const std::vector<float> phrase = sung_phrase();
    Rig r;
    CHECK(make_rig(r, "test_tune_e2e", phrase));
    const std::string before = slurp(r.take);

    Report rep;
    CHECK(correct_and_measure(r, rep, true));
    std::printf("synthetic: %zu notes, worst %.1f -> %.1f cents (mean %.1f), edge ratio %.2f, %.2f s render\n",
                rep.notes, rep.worst_before, rep.worst_after, rep.mean_after, rep.edge_ratio, seconds_of_tune);
    CHECK(rep.notes == 5);
    CHECK(rep.worst_before > 25.0);
    CHECK(rep.worst_after < 12.0);
    CHECK(rep.clicks == 0 && rep.edge_ratio < 1.6);
    CHECK(slurp(r.take) == before);

    // A new file beside its sidecar, which names the take from the session.
    const model::Source* made = source_of(r);
    CHECK(made != nullptr && made->path == "Audio Files/Audio 1_pitch_01.wav");
    pitch::TuneSidecar sc;
    std::string why;
    CHECK(pitch::read_tune_sidecar(slurp(r.cfg.dir + "/Audio Files/Audio 1_pitch_01.tune.json"), sc, why));
    CHECK(sc.original_path == "Audio Files/take.wav" && sc.spec.notes.size() == 5);

    // Undo plays the take; redo the copy.
    model::ReplicationUpdate u;
    CHECK(r.doc->undo(u, why) && source_of(r)->id == r.take_id);
    CHECK(r.doc->redo(u, why) && source_of(r)->path == made->path);

    // Re-edit: the editor reads the original again (never the tuned copy),
    // and the second render comes from the take.
    std::vector<float> again;
    CHECK(original_audio(r, again) && again == phrase);
    CHECK(correct_and_measure(r, rep, false));
    CHECK(source_of(r)->path == "Audio Files/Audio 1_pitch_02.wav");
    CHECK(pitch::read_tune_sidecar(slurp(r.cfg.dir + "/Audio Files/Audio 1_pitch_02.tune.json"), sc, why));
    CHECK(sc.original_path == "Audio Files/take.wav");
    CHECK(rep.worst_after < 12.0 && rep.clicks == 0);

    // Trim the first note away: the region now plays the copy from 0.8 s, and
    // the next edit must line the notes up with the original there.
    model::TrimRegion trim;
    trim.playlist = r.playlist;
    trim.region = r.region;
    trim.edge = model::Edge::Start;
    trim.to = kAt + model::Frames(0.8 * kRate);
    CHECK(r.doc->apply(trim, u, why));
    CHECK(original_audio(r, again));
    CHECK(std::equal(again.begin(), again.end(), phrase.begin() + long(0.8 * kRate)));
    CHECK(correct_and_measure(r, rep, true));
    std::printf("trimmed:   %zu notes, worst %.1f -> %.1f cents, edge ratio %.2f\n", rep.notes,
                rep.worst_before, rep.worst_after, rep.edge_ratio);
    CHECK(rep.notes == 4 && rep.worst_after < 12.0 && rep.clicks == 0);
    CHECK(slurp(r.take) == before);
    fs::remove_all(r.cfg.dir);
    return 0;
}

// A note moved 80 ms late is heard there, in tune, in the file the region
// plays; what follows it stays put and the take is not touched (ADR-0398).
// The unedited list then brings the take's own samples back.
int test_a_note_moved_in_time() {
    const auto level = [](double t) {
        return voicesynth::note_level(0.4, 0.9, 0.03)(t) + voicesynth::note_level(1.3, 1.8, 0.03)(t) +
               voicesynth::note_level(2.2, 2.6, 0.03)(t);
    };
    const std::vector<float> phrase =
        voicesynth::sing(3.0, kRate, [](double) { return 220.0; }, level, voicesynth::vowel_a()).samples;
    Rig r;
    CHECK(make_rig(r, "test_tune_e2e_time", phrase));
    const std::string before = slurp(r.take);
    pitch::VoiceAnalysis a;
    CHECK(analyse(phrase, a) && a.notes.size() == 3);
    api::TuneSpec spec;
    for (const pitch::VoiceNote& n : a.notes) {
        api::TuneNote t;
        t.start = n.start, t.end = n.end;
        t.correction_pct = 0, t.drift_pct = 100;
        spec.notes.push_back(t);
    }
    spec.notes[1].move_start = spec.notes[1].move_end = 3840;
    std::string err;
    CHECK(tune(r, spec, err));
    std::vector<float> out;
    CHECK(region_audio(r, out) && out.size() == phrase.size());
    const auto heard_from = [](const std::vector<float>& x, double from) {
        std::size_t i = std::size_t(from * kRate);
        while (i < x.size() && std::fabs(x[i]) < 0.05f) ++i;
        return double(i) / kRate;
    };
    CHECK(std::fabs(heard_from(out, 1.1) - heard_from(phrase, 1.1) - 0.080) < 0.006);
    // Within a 24-bit step: the session's file format may round.
    const auto same_from = [&](double from) {
        for (std::size_t i = std::size_t(from * kRate); i < out.size(); ++i) {
            if (std::fabs(out[i] - phrase[i]) > 2.5e-7f) return false;
        }
        return true;
    };
    CHECK(same_from(2.15) && !same_from(1.0));
    CHECK(slurp(r.take) == before);

    // A note moved off the region is refused and nothing changes.
    const std::string playing = source_of(r)->path;
    api::TuneSpec off = spec;
    off.notes[2].move_start = off.notes[2].move_end = 48000;
    CHECK(!tune(r, off, err) && err.find("past the region") != std::string::npos);
    CHECK(source_of(r)->path == playing);

    spec.notes.resize(1);  // as sung: nothing moved, nothing tuned
    CHECK(tune(r, spec, err) && region_audio(r, out) && same_from(0.0));
    fs::remove_all(r.cfg.dir);
    return 0;
}

// Not CI: the same path on a real take, printed.
int try_real_take(const char* path) {
    std::vector<float> mono;
    WavReader rd;
    std::string why;
    CHECK(rd.open(path, why) && rd.sample_rate() == kRate);
    CHECK(read_mono(path, 0, rd.frames(), mono));
    Rig r;
    CHECK(make_rig(r, "test_tune_e2e_real", mono));
    const std::string before = slurp(r.take);
    Report rep;
    CHECK(correct_and_measure(r, rep, true));
    std::printf("real take: %.1f s, %zu notes, worst %.1f -> %.1f cents, mean after %.1f, "
                "edges over 2x: %d (worst %.2f), render %.2f s (%.2f s per minute)\n",
                double(mono.size()) / kRate, rep.notes, rep.worst_before, rep.worst_after, rep.mean_after,
                rep.clicks, rep.edge_ratio, seconds_of_tune, seconds_of_tune * 60.0 * kRate / double(mono.size()));
    CHECK(slurp(r.take) == before);
    if (const char* keep = std::getenv("SONORA_TUNE_E2E_OUT")) {
        fs::copy_file(r.cfg.dir + "/" + source_of(r)->path, keep, fs::copy_options::overwrite_existing);
    }
    fs::remove_all(r.cfg.dir);
    return 0;
}

}  // namespace

int main() {
    if (const char* real = std::getenv("SONORA_TUNE_E2E_WAV")) return try_real_take(real);
    if (test_synthetic_phrase() != 0) return 1;
    if (test_a_note_moved_in_time() != 0) return 1;
    std::printf("ok\n");
    return 0;
}
