// SPDX-License-Identifier: GPL-3.0-or-later
//
// The honest line for every measure that is not green (ADR-0318 §1 "Honest
// failure"): which, by how much, and why the chain could not do better. Never
// a name of an artist or product; figures and the operator's own bands only.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "master_pipeline.h"

namespace sonora::analyze::master {
namespace {

std::string fmt(const char* f, double a = 0.0, double b = 0.0, double c = 0.0) {
    char buf[256];
    std::snprintf(buf, sizeof buf, f, a, b, c);
    return buf;
}

// The limiting the target asks of the untreated mix: the gain it needs minus
// the headroom the mix has below the ceiling.
double limiting_needed_db(const MasterReport& r) {
    const double gain = r.target.lufs - r.before.integrated_lufs;
    const double headroom = r.target.ceiling_dbtp - r.before.true_peak_dbtp;
    return std::max(0.0, gain - headroom);
}

int worst_band(const MasterDiagnosis& d, bool core) {
    int worst = -1;
    double w = 0.0;
    for (int b = 0; b < kThirdOctaveBands; ++b)
        if (d.band_valid[b] && band_is_core(b) == core && std::fabs(d.deviation_db[b]) > w) {
            w = std::fabs(d.deviation_db[b]);
            worst = b;
        }
    return worst;
}

std::string band_note(const MasterDiagnosis& d, bool core) {
    const int b = worst_band(d, core);
    if (b < 0) return "";
    return fmt("%.0f Hz is %.1f dB ", kThirdOctaveHz[b], std::fabs(d.deviation_db[b])) +
           (d.deviation_db[b] > 0.0 ? "above" : "below") +
           " the target curve after the chain: past what bounded corrective moves can reach; fix it in the mix";
}

std::string note_for(const FeatureResidual& x, const MasterReport& r, const MasterTolerances& tol) {
    const std::string& v = x.value;
    if (v == "integrated_lufs") {
        const double need = limiting_needed_db(r);
        if (need > tol.crest_loss_db)
            return fmt("target needs %.1f dB of limiting; the crest cost would pass its %.1f dB limit; lower the target or fix in the mix",
                       need, tol.crest_loss_db);
        return fmt("%.1f LU from the target after the bounded gain correction; lower the target or fix in the mix",
                   x.distance);
    }
    if (v == "true_peak") return fmt("%.2f dB over the ceiling", r.after.true_peak_dbtp - r.target.ceiling_dbtp);
    if (v == "band_core") return band_note(r.after, true);
    if (v == "band_edge") return band_note(r.after, false);
    if (v == "band_rms") return fmt("the balance is %.1f dB RMS from the target curve", x.distance);
    if (v == "crest_loss")
        return fmt("the chain costs %.1f dB of crest (limit %.1f dB): lower the target or fix in the mix", x.distance,
                   tol.crest_loss_db);
    if (v == "quiet_gr")
        return fmt("quiet passages lose up to %.1f dB (pumping): the limiter is working on material it should not touch",
                   x.distance);
    if (v == "correlation") return fmt("stereo correlation %.2f is below what the mix started with", r.after.correlation);
    if (v == "mono_loss") return fmt("a band loses %.1f dB when summed to mono", x.distance);
    return "";
}

}  // namespace

// The crest of the mix itself, as a verdict of its own (a pass or fail row, as
// the true peak's): the chain cannot cost a crest the mix no longer has, so
// "crest_loss" is green on a crushed mix; this row is not. Distance is the
// shortfall of peak-to-loudness under ADR-0046's dense limit.
static FeatureResidual mix_crest_row(const MasterDiagnosis& before) {
    FeatureResidual r;
    r.family = "master";
    r.value = "crest_mix";
    r.distance = std::max(0.0, kDensePlrDb - before.plr_db) + 1e-9;
    r.tolerance = 1e-6;
    r.verdict = verdict_for(r.distance, r.tolerance);
    r.note = fmt("the mix is already crushed (crest %.1f dB, peak to loudness %.1f dB, under %.0f dB): no master chain can give "
                 "that back; fix it in the mix", before.crest_db, before.plr_db, kDensePlrDb);
    return r;
}

void annotate_residuals(MasterReport& report, const MasterTolerances& tol) {
    for (FeatureResidual& x : report.proposal.residuals) {
        x.note = x.verdict == Verdict::Green ? std::string() : note_for(x, report, tol);
        // A mix that was crushed before it came here: the crest row says so
        // even when the chain itself cost nothing.
        if (x.value == "crest_loss" && report.before.plr_db < kDensePlrDb)
            x.note += (x.note.empty() ? "" : "; ") + fmt("the mix itself is already dense (crest %.1f dB)", report.before.crest_db);
    }
    if (report.before.plr_db < kDensePlrDb) report.proposal.residuals.push_back(mix_crest_row(report.before));
}

}  // namespace sonora::analyze::master
