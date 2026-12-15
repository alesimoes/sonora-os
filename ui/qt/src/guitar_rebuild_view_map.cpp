// SPDX-License-Identifier: GPL-3.0-or-later
#include "guitar_rebuild_view_map.h"

#include <QString>
#include <QStringList>
#include <QVariantList>

namespace sonora::ui {

using namespace ui_guitar_rebuild;

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

QString tone(Verdict v) {
    return v == Verdict::Within ? QStringLiteral("within") : v == Verdict::Beyond ? QStringLiteral("beyond")
                                                                                  : QStringLiteral("none");
}

QString state_key(State s) {
    switch (s) {
    case State::IdleNoReference: return "idle_no_reference";
    case State::IdleNoRegion: return "idle_no_region";
    case State::IdleNoBus: return "idle_no_bus";
    case State::IdleReady: return "idle_ready";
    case State::Analysing: return "analysing";
    case State::ResultMatched: return "result_matched";
    case State::ResultPartly: return "result_partly";
    case State::ResultNoChange: return "result_no_change";
    case State::RefusedRecording: return "refused_recording";
    case State::Stale: return "stale";
    case State::Applied: return "applied";
    case State::UndoRefused: return "undo_refused";
    case State::ReferenceInvalid: return "reference_invalid";
    case State::ReferenceTooShort: return "reference_too_short";
    case State::RegionSilent: return "region_silent";
    case State::Error: return "error";
    case State::Interrupted: return "interrupted";
    case State::InvalidProposal: return "invalid_proposal";
    case State::NoAnalyzer: return "no_analyzer";
    case State::ApplyRefused: return "apply_refused";
    }
    return {};
}

QVariantMap meter(const MeterRow& r) {
    QVariantMap m;
    m["name"] = q(r.name);
    m["range"] = q(r.range);
    m["now"] = q(r.now);
    m["target"] = q(r.target);
    m["after"] = q(r.after);
    m["nowDb"] = r.now_db;
    m["targetDb"] = r.target_db;
    m["afterDb"] = r.after_db;
    m["ceiling"] = r.ceiling;
    m["tone"] = tone(r.verdict);
    m["word"] = q(r.verdict_word);
    m["accessible"] = q(r.accessible);
    return m;
}

QVariantMap index_row(const IndexRow& r) {
    QVariantMap m;
    m["name"] = q(r.name);
    m["value"] = q(r.value);
    m["limit"] = q(r.limit);
    m["tone"] = tone(r.verdict);
    m["word"] = q(r.verdict_word);
    return m;
}

QVariantMap layer(const LayerCardView& c) {
    QVariantMap m;
    m["name"] = q(c.name);
    m["band"] = q(c.band);
    m["notch"] = q(c.notch);
    m["drive"] = q(c.drive);
    m["send"] = q(c.send);
    m["width"] = q(c.width);
    m["accessible"] = q(c.accessible);
    return m;
}

QVariantMap point(const CurvePoint& p) {
    QVariantMap m;
    m["hz"] = p.hz;
    m["nowDb"] = p.now_db;
    m["targetDb"] = p.target_db;
    m["afterDb"] = p.after_db;
    m["remainingDb"] = p.remaining_db;
    return m;
}

QVariantMap enabled(const View& v) {
    QVariantMap m;
    m["chooseFile"] = v.can_choose_file;
    m["region"] = v.can_region;
    m["suggest"] = v.can_suggest;
    m["useRegion"] = v.can_use_region;
    m["chooseBus"] = v.can_choose_bus;
    m["analyse"] = v.can_analyse;
    m["apply"] = v.can_apply;
    m["undo"] = v.can_undo;
    m["stop"] = v.can_cancel_run;
    m["close"] = v.can_close;
    return m;
}

template <typename T, typename F>
QVariantList list(const std::vector<T>& in, F&& f) {
    QVariantList out;
    for (const auto& x : in) out << f(x);
    return out;
}

}  // namespace

QVariantMap guitar_rebuild_view_map(const View& v) {
    QVariantMap m;
    m["state"] = state_key(v.state);
    m["status"] = q(v.status);
    m["approximate"] = q(v.approximate);
    m["help"] = q(v.help);
    m["referenceName"] = q(v.reference_name);
    m["lengthS"] = v.length_s;
    m["regionStartS"] = v.region_start_s;
    m["regionEndS"] = v.region_end_s;
    m["haveRegion"] = v.have_region;
    m["regionConfirmed"] = v.region_confirmed;
    m["regionReadout"] = q(v.region_readout);
    m["busIndex"] = v.bus_index;
    m["busText"] = q(v.bus_text);
    m["busNames"] = list(v.buses, [](const BusChoice& b) { return q(b.name); });
    m["enabled"] = enabled(v);
    m["hasResult"] = v.has_result;
    m["greyed"] = v.greyed;
    m["applied"] = v.applied;
    m["analyseLabel"] = q(v.analyse_label);
    m["toleranceDb"] = v.tolerance_db;
    m["toleranceText"] = q(v.tolerance_text);
    m["canSetTolerance"] = v.can_set_tolerance;
    m["withinTolerance"] = v.within_tolerance;
    m["toleranceVerdict"] = q(v.tolerance_verdict);
    m["iterationsText"] = q(v.iterations_text);
    m["willRenderTrack"] = v.will_render_track;
    m["applyNote"] = q(v.apply_note);
    m["stopLabel"] = q(v.stop_label);
    m["step"] = v.step;
    m["iteration"] = v.iteration;
    m["residual"] = q(v.residual);
    m["meters"] = list(v.meters, meter);
    m["mud"] = index_row(v.mud);
    m["harsh"] = index_row(v.harsh);
    m["eqTitle"] = q(v.eq_title);
    m["eqRows"] = list(v.eq_rows, q);
    m["eqEmpty"] = q(v.eq_empty);
    m["layersTitle"] = q(v.layers_title);
    m["layers"] = list(v.layers, layer);
    m["layersEmpty"] = q(v.layers_empty);
    m["summary"] = q(v.summary);
    m["loudnessOver"] = v.loudness_over;
    m["correlationUnder"] = v.correlation_under;
    m["notes"] = list(v.notes, q);
    m["curveRows"] = list(v.curve_rows, q);
    m["curve"] = list(v.curve, point);
    return m;
}

}  // namespace sonora::ui
