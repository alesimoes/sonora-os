// SPDX-License-Identifier: GPL-3.0-or-later
#include "tone_extractor.h"

#include <cmath>

#include "tone_audio.h"
#include "tone_spectral.h"

namespace sonora::analyze::tonematch {
namespace {

FeatureValue* slot(FeatureSet& s, const char* family, const char* id) {
    for (auto& f : s.families)
        if (f.family == family)
            for (auto& v : f.values)
                if (v.id == id) return &v;
    return nullptr;
}

bool wants(const InstrumentProfile& p, const char* family) {
    for (const auto& f : p.families)
        if (f == family) return true;
    return false;
}

bool prepared_signal(const MonoBuffer& audio, std::vector<float>& x, std::string& error) {
    MonoBuffer at_rate;
    if (!resample_mono(audio, kAnalysisRate, at_rate, error)) return false;
    for (float v : at_rate.samples)
        if (!std::isfinite(v)) {
            error = "tonematch: the audio holds a non-finite sample";
            return false;
        }
    x = std::move(at_rate.samples);
    if (!normalise_rms(x, kAnalysisLevelDb)) {
        error = "tonematch: the audio is silent";
        return false;
    }
    return true;
}

}  // namespace

bool ToneFeatureExtractor::extract(const MonoBuffer& audio, const InstrumentProfile& profile, FeatureSet& out,
                                   std::string& error) {
    std::vector<float> x;
    if (!prepared_signal(audio, x, error)) return false;
    FeatureSet set = make_feature_set(profile.families);

    if (wants(profile, "spectrum") || wants(profile, "fizz")) {
        const LongTermSpectrum lt = long_term_spectrum(x, kAnalysisRate);
        if (FeatureValue* v = slot(set, "spectrum", "fine_db")) fill_fine_spectrum(lt, *v);
        FeatureValue* flat = slot(set, "fizz", "flatness");
        FeatureValue* lvl = slot(set, "fizz", "level_db");
        if (flat && lvl) fill_fizz(lt, *flat, *lvl);
    }
    if (FeatureValue* v = slot(set, "timbre", "mfcc")) fill_mfcc(x, kAnalysisRate, *v);
    if (wants(profile, "harmonics")) {
        std::vector<NoteSpan> notes;
        if (hint_) {
            notes = *hint_;
        } else {
            std::string why;
            track_notes(x, kAnalysisRate, notes, why);  // no note: the families stay invalid
        }
        FeatureValue* lv = slot(set, "harmonics", "levels_db");
        FeatureValue* oe = slot(set, "harmonics", "odd_even_db");
        FeatureValue* sl = slot(set, "harmonics", "slope_db_per_10db");
        if (lv && oe && sl) fill_harmonics(x, kAnalysisRate, notes, *lv, *oe, *sl);
    }
    FeatureValue* crest = slot(set, "dynamics", "crest_db");
    FeatureValue* os = slot(set, "dynamics", "onset_sustain_db");
    FeatureValue* dk = slot(set, "dynamics", "decay_ms");
    if (crest && os && dk) fill_dynamics(x, kAnalysisRate, *crest, *os, *dk);
    out = std::move(set);
    return true;
}

std::vector<NoteSpan> di_note_hint(const MonoBuffer& di) {
    std::vector<NoteSpan> notes;
    MonoBuffer at_rate;
    std::string error;
    if (!resample_mono(di, kAnalysisRate, at_rate, error) || !normalise_rms(at_rate.samples, kAnalysisLevelDb))
        return notes;
    track_notes(at_rate.samples, kAnalysisRate, notes, error);
    return notes;
}

}  // namespace sonora::analyze::tonematch
