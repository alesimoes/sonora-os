// SPDX-License-Identifier: GPL-3.0-or-later
//
// The cost panel (spec 2.6, 4.1): always present, `-` for every chain figure
// until a report exists. The crest row carries two numbers: what the target
// needs (an estimate, see crest_needed_estimate_db) and what the chain
// achieved; red on the first is the honest signal that the target asks for
// more limiting than the crest allows.
#include <algorithm>
#include <cmath>

#include "sonora/ui_master_assistant/master_format.h"

namespace sonora::ui_master {

using namespace sonora::analyze;

double loudness_shortfall_lu(const MasterReport& r) {
    const double miss = r.target.lufs - r.after.integrated_lufs;
    return miss > MasterTolerances{}.lufs_lu ? miss : 0.0;
}

double crest_needed_estimate_db(const MasterReport& r) {
    return std::max(0.0, crest_loss_db(r.cost)) + loudness_shortfall_lu(r);
}

namespace {

constexpr double kAmberMarginDb = 0.5;

RowView streaming_row(double target_lufs) {
    const double down = turn_down_at(target_lufs, -14.0);
    RowView r;
    r.label = down > 0.0 ? fmt("Services at -14 LUFS turn this master down %.1f dB.", down)
                         : std::string("Services at -14 LUFS: no turn-down at this target.");
    return r;
}

RowView album_row(double target_lufs) {
    const double down = turn_down_at(target_lufs, -16.0);
    RowView r;
    r.label = down > 0.0 ? fmt("Album at -16 LUFS turns it down %.1f dB.", down)
                         : std::string("Album at -16 LUFS: no turn-down at this target.");
    return r;
}

const FeatureResidual* residual(const MasterReport& r, const char* value) {
    for (const auto& x : r.proposal.residuals)
        if (x.value == value) return &x;
    return nullptr;
}

RowView dash_row(const char* label) {
    RowView r;
    r.label = label;
    r.readout = "-";
    return r;
}

void chain_rows(const MasterReport& r, std::vector<RowView>& out) {
    const double limit = crest_limit_db(r.target);
    const double loss = crest_loss_db(r.cost);
    const double needed = crest_needed_estimate_db(r);

    RowView gr;
    gr.label = "Gain reduction";
    gr.readout = fmt("peak %.1f dB   average %.1f dB", r.cost.gr_peak_db, r.cost.gr_average_db);
    out.push_back(gr);

    RowView crest;
    crest.label = "Crest (peak/RMS)";
    crest.readout = fmt("before %.1f  after %.1f dB  loss %.1f of %.1f dB limit", r.cost.crest_before_db,
                        r.cost.crest_after_db, loss, limit);
    out.push_back(crest);

    RowView need;
    need.label = "Needed for target (estimated)";
    need.readout = fmt("%.1f dB (limit %.1f dB)", needed, limit);
    need.tone = needed > limit ? Tone::Beyond : Tone::Within;
    need.chip = tone_word(need.tone);
    if (needed > limit) need.note = "the target asks for more crest than the limit allows";
    out.push_back(need);

    RowView got;
    got.label = "Achieved by the chain";
    got.readout = fmt("%.1f dB", loss);
    got.tone = loss > limit ? Tone::Beyond : loss > limit - kAmberMarginDb ? Tone::Close : Tone::Within;
    got.chip = tone_word(got.tone);
    out.push_back(got);

    RowView lra;
    lra.label = "LRA";
    lra.readout = fmt("%.1f -> %.1f LU (information)", r.cost.lra_before_lu, r.cost.lra_after_lu);
    out.push_back(lra);

    RowView quiet;
    quiet.label = "Quiet 10 s gain reduction";
    if (const FeatureResidual* q = residual(r, "quiet_gr")) {
        quiet.readout = fmt("%.1f dB of %.1f dB", q->distance, q->tolerance);
        quiet.tone = tone_of(q->verdict);
        quiet.chip = tone_word(quiet.tone);
    } else {
        quiet.readout = "not measured";
    }
    out.push_back(quiet);
}

}  // namespace

std::vector<RowView> cost_rows(const MasterReport* report, const LoudnessTarget& t) {
    std::vector<RowView> out;
    if (report) {
        chain_rows(*report, out);
    } else {
        for (const char* label : {"Gain reduction", "Crest (peak/RMS)", "Needed for target (estimated)",
                                  "Achieved by the chain", "LRA", "Quiet 10 s gain reduction"})
            out.push_back(dash_row(label));
    }
    out.push_back(streaming_row(t.lufs));
    out.push_back(album_row(t.lufs));
    return out;
}

std::string dynamic_line(const MasterReport& r) {
    const double loss = crest_loss_db(r.cost);
    const double down = turn_down_at(r.target.lufs, -14.0);
    if (down <= 0.0 || loss <= 0.0) return {};
    return fmt("You pay %.1f dB of crest for a level that streaming services turn down %.1f dB.", loss, down);
}

}  // namespace sonora::ui_master
