// SPDX-License-Identifier: GPL-3.0-or-later
#include "sonora/ui_master_assistant/master_format.h"

#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>

namespace sonora::ui_master {

using namespace sonora::analyze;

std::string fmt(const char* format, ...) {
    char buf[256];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buf, sizeof buf, format, args);
    va_end(args);
    return buf;
}

const char* state_name(State s) noexcept {
    switch (s) {
    case State::NoSource: return "no_source";
    case State::Empty: return "empty";
    case State::NoAudio: return "no_audio";
    case State::NoRegion: return "no_region";
    case State::NoReference: return "no_reference";
    case State::RefUnreadable: return "ref_unreadable";
    case State::RefTooShort: return "ref_too_short";
    case State::Analysing: return "analysing";
    case State::Matched: return "matched";
    case State::PartlyMatched: return "partly_matched";
    case State::BudgetReached: return "budget_reached";
    case State::CrestLimit: return "crest_limit";
    case State::FixInMix: return "fix_in_mix";
    case State::AlreadyDense: return "already_dense";
    case State::Edited: return "edited";
    case State::Cancelled: return "cancelled";
    case State::Interrupted: return "interrupted";
    case State::Error: return "error";
    case State::Applied: return "applied";
    }
    return "empty";
}

const char* tone_word(Tone t) noexcept {
    switch (t) {
    case Tone::Within: return "WITHIN";
    case Tone::Close: return "CLOSE";
    case Tone::Beyond: return "BEYOND";
    case Tone::None: break;
    }
    return "";
}

Tone tone_of(Verdict v) noexcept {
    switch (v) {
    case Verdict::Green: return Tone::Within;
    case Verdict::Amber: return Tone::Close;
    case Verdict::Red: return Tone::Beyond;
    }
    return Tone::Beyond;
}

double crest_limit_db(const LoudnessTarget& t) noexcept { return tolerances_for(t).crest_loss_db; }

std::string target_label(const LoudnessTarget& t) {
    std::string name = master_destination_name(t.destination);
    name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
    const bool whole = std::fabs(t.lufs - std::round(t.lufs)) < 0.05;
    return name + " " + (whole ? fmt("%.0f", t.lufs) : fmt("%.1f", t.lufs));
}

std::string target_text(const LoudnessTarget& t) {
    return fmt("Integrated %.1f LUFS    True peak ceiling %.1f dBTP", t.lufs, t.ceiling_dbtp);
}

namespace {

Tone band_tone(double deviation, double tolerance) noexcept {
    const double d = std::fabs(deviation);
    return d <= tolerance ? Tone::Within : d <= kFixInMixBandDb ? Tone::Close : Tone::Beyond;
}

std::string too_much_or_little(double dev) {
    return fmt("%.1f dB too %s", std::fabs(dev), dev >= 0.0 ? "much" : "little");
}

std::string hz_text(int hz) { return hz >= 1000 ? fmt("%g kHz", hz / 1000.0) : fmt("%d Hz", hz); }

}  // namespace

std::vector<Tile> diagnosis_tiles(const MasterDiagnosis& d, const LoudnessTarget& t) {
    std::vector<Tile> out;
    const double miss = std::fabs(t.lufs - d.integrated_lufs);
    Tile lufs;
    lufs.value = fmt("%.1f LUFS", d.integrated_lufs);
    lufs.caption = miss <= 0.5 ? std::string("on target") : fmt("%.1f dB to target", miss);
    lufs.tone = miss <= 0.5 ? Tone::Within : miss <= 1.0 ? Tone::Close : Tone::Beyond;
    lufs.chip = tone_word(lufs.tone);
    out.push_back(lufs);

    Tile tp;
    const double over = d.true_peak_dbtp - t.ceiling_dbtp;
    tp.value = fmt("%.1f dBTP", d.true_peak_dbtp);
    tp.caption = over > 0.0 ? fmt("over ceiling by %.1f dB", over) : fmt("under ceiling by %.1f dB", -over);
    tp.tone = over > 0.0 ? Tone::Beyond : Tone::Within;
    tp.chip = tone_word(tp.tone);
    out.push_back(tp);

    Tile st;
    st.value = fmt("%.1f LUFS", d.max_short_term_lufs);
    st.caption = "short-term max";
    out.push_back(st);

    Tile lra;
    lra.value = fmt("LRA %.1f LU", d.loudness_range_lu);
    lra.caption = "info only";
    out.push_back(lra);
    return out;
}

std::vector<BandBar> band_bars(const MasterDiagnosis& shown, const MasterDiagnosis* before) {
    const MasterTolerances tol;
    std::vector<BandBar> out;
    for (int i = 0; i < kThirdOctaveBands; ++i) {
        BandBar b;
        b.hz = static_cast<int>(kThirdOctaveHz[static_cast<std::size_t>(i)]);
        b.valid = shown.band_valid[static_cast<std::size_t>(i)];
        b.tolerance_db = band_is_core(i) ? tol.band_core_db : tol.band_edge_db;
        if (before && before->band_valid[static_cast<std::size_t>(i)]) {
            b.has_before = true;
            b.before_db = before->deviation_db[static_cast<std::size_t>(i)];
        }
        if (!b.valid) {
            b.tip = hz_text(b.hz) + ": not measured";
        } else {
            b.deviation_db = shown.deviation_db[static_cast<std::size_t>(i)];
            b.tone = band_tone(b.deviation_db, b.tolerance_db);
            b.fix_in_mix = std::fabs(b.deviation_db) > kFixInMixBandDb;
            b.tip = hz_text(b.hz) + ": " + too_much_or_little(b.deviation_db);
        }
        out.push_back(std::move(b));
    }
    return out;
}

std::string worst_band_text(const MasterDiagnosis& d) {
    int worst = -1;
    for (int i = 0; i < kThirdOctaveBands; ++i) {
        const auto k = static_cast<std::size_t>(i);
        if (d.band_valid[k] && (worst < 0 || std::fabs(d.deviation_db[k]) > std::fabs(d.deviation_db[static_cast<std::size_t>(worst)])))
            worst = i;
    }
    if (worst < 0) return "Worst: not measured";
    const auto k = static_cast<std::size_t>(worst);
    return "Worst: " + hz_text(static_cast<int>(kThirdOctaveHz[k])) + ", " + too_much_or_little(d.deviation_db[k]);
}

std::vector<RowView> stereo_rows(const MasterDiagnosis& d) {
    const MasterTolerances tol;
    std::vector<RowView> out;
    RowView corr;
    corr.label = "Correlation";
    corr.readout = fmt("%.2f", d.correlation);
    corr.tone = d.correlation >= tol.correlation_min ? Tone::Within : Tone::Beyond;
    corr.chip = tone_word(corr.tone);
    out.push_back(corr);

    RowView side;
    side.label = "Low-end side";
    side.readout = fmt("%.0f dB", d.low_side_db);
    if (d.low_side_db > 0.0) {
        side.tone = Tone::Beyond;
        side.chip = "FIX IN MIX";
    }
    out.push_back(side);

    RowView mono;
    mono.label = "Worst mono loss";
    double worst = -1.0;
    int worst_hz = 0;
    for (int i = 0; i < kThirdOctaveBands; ++i) {
        const auto k = static_cast<std::size_t>(i);
        const double hz = kThirdOctaveHz[k];
        if (!d.band_valid[k] || hz < 60.0 || hz > 8000.0) continue;
        if (d.mono_loss_db[k] > worst) {
            worst = d.mono_loss_db[k];
            worst_hz = static_cast<int>(hz);
        }
    }
    if (worst < 0.0) {
        mono.readout = "not measured";
    } else {
        mono.readout = fmt("%.1f dB at ", worst) + hz_text(worst_hz);
        mono.tone = worst <= tol.mono_loss_db ? Tone::Within : Tone::Beyond;
        mono.chip = tone_word(mono.tone);
    }
    out.push_back(mono);
    return out;
}

namespace {

struct MeasureName {
    const char* value;
    const char* label;
    const char* unit;
};
constexpr MeasureName kMeasures[] = {
    {"integrated_lufs", "Integrated loudness", "LU"},
    {"true_peak", "True peak", "dB"},
    {"band_core", "Balance, 125 Hz to 8 kHz (worst band)", "dB"},
    {"band_edge", "Balance, outside the core (worst band)", "dB"},
    {"band_rms", "Balance, RMS", "dB"},
    {"crest_loss", "Crest loss", "dB"},
    {"quiet_gr", "Quiet passages, gain reduction", "dB"},
    {"correlation", "Stereo correlation", ""},
    {"mono_loss", "Mono-sum loss", "dB"},
};

}  // namespace

std::vector<RowView> measure_rows(const MasterReport& r) {
    std::vector<RowView> out;
    for (const FeatureResidual& x : r.proposal.residuals) {
        RowView row;
        row.label = x.value;
        const char* unit = "dB";
        for (const auto& m : kMeasures)
            if (x.value == m.value) {
                row.label = m.label;
                unit = m.unit;
            }
        row.readout = fmt("%.1f %s (tolerance %.1f)", x.distance, unit, x.tolerance);
        row.tone = tone_of(x.verdict);
        row.chip = tone_word(row.tone);
        row.note = x.verdict == Verdict::Green ? std::string() : x.note;
        out.push_back(std::move(row));
    }
    return out;
}

int count_tone(const std::vector<RowView>& rows, Tone t) {
    int n = 0;
    for (const auto& r : rows) n += r.tone == t ? 1 : 0;
    return n;
}

}  // namespace sonora::ui_master
