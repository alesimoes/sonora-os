// SPDX-License-Identifier: GPL-3.0-or-later
//
// The insert panel's live graphs (ADR-0272): what the views are told about
// the plugin's bands and threshold, the spectrum and history sections of its
// telemetry, and the gestures that turn a drag into parameter edits.
#include <QString>

#include <algorithm>
#include <cmath>

#include "band_view.h"
#include "insert_model.h"
#include "insert_param_range.h"

namespace sonora::ui {

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

QVariantList floats(const std::vector<float>& v) {
    QVariantList out;
    out.reserve(static_cast<qsizetype>(v.size()));
    for (float x : v) out << static_cast<qreal>(x);
    return out;
}

// "bell1" of a band whose frequency is "bell1_freq", empty when the key is not so.
std::string band_stem(const api::PluginParam& freq) {
    const std::string tail = "_freq";
    if (freq.key.size() <= tail.size() || freq.key.compare(freq.key.size() - tail.size(), tail.size(), tail) != 0)
        return {};
    return freq.key.substr(0, freq.key.size() - tail.size());
}

// Another setting of the same band ("_place", "_range"), or null: most
// plug-ins have none.
const api::PluginParam* band_sibling(const api::PluginInfo& plugin, const api::PluginParam& freq, const char* tail) {
    const std::string stem = band_stem(freq);
    if (stem.empty()) return nullptr;
    for (const api::PluginParam& p : plugin.params)
        if (p.key == stem + tail) return &p;
    return nullptr;
}

// A meter of the band's own, empty when the plug-in publishes none: "_dyn",
// how far it stands from its set gain, or "_level", what its threshold is
// compared with.
QString band_meter(const api::PluginInfo& plugin, const api::PluginParam& freq, const char* tail) {
    const std::string stem = band_stem(freq);
    if (stem.empty()) return {};
    const std::string id = stem + tail;
    for (const api::PluginMeterInfo& m : plugin.meters)
        if (m.id == id) return q(id);
    return {};
}

// Wheel steps are a sixth of an octave of Q each.
constexpr double kQStepOctaves = 1.0 / 6.0;

}  // namespace

void InsertModel::setGraphLink(GraphWatch::Sender send, GraphWatch::Capability available) {
    graph_watch_.set_link(std::move(send), std::move(available));
    syncGraphWatch();
}

void InsertModel::setGraphsVisible(bool visible) {
    if (visible == graphs_visible_) return;
    graphs_visible_ = visible;
    syncGraphWatch();
    emit graphsVisibleChanged();
}

// Only a frequency graph draws a spectrum, so only it costs the plugin the
// copy; everything else watches nothing.
void InsertModel::syncGraphWatch() {
    const bool wanted = graphs_visible_ && panel_insert_ != kNoId && graph_kind_ == QLatin1String("frequency");
    graph_watch_.want(wanted ? panel_insert_ : 0);
}

namespace {

// Same handles: positions follow the parameter values, so only which
// parameters the nodes drive makes the layout change.
bool same_handles(const std::vector<api::PluginGraphNode>& a, const std::vector<api::PluginGraphNode>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i].kind != b[i].kind || a[i].x_param != b[i].x_param || a[i].y_param != b[i].y_param ||
            a[i].q_param != b[i].q_param || a[i].on_param != b[i].on_param || a[i].active != b[i].active)
            return false;
    }
    return true;
}

}  // namespace

std::vector<GraphBand> InsertModel::panel_bands(const api::PluginInfo& plugin, const std::string& curve_id) const {
    if (graph_wire_insert_ == panel_insert_ && !graph_wire_nodes_.empty()) {
        std::vector<GraphBand> wire = graph_bands_from_nodes(plugin, graph_wire_nodes_);
        if (!wire.empty()) return wire;
    }
    return graph_bands(plugin, curve_id);
}

GraphThreshold InsertModel::panel_threshold(const api::PluginInfo& plugin) const {
    if (graph_wire_insert_ == panel_insert_ && !graph_wire_nodes_.empty()) {
        const GraphThreshold wire = graph_threshold_from_nodes(plugin, graph_wire_nodes_);
        if (wire.threshold != nullptr) return wire;
    }
    return graph_threshold(plugin);
}

void InsertModel::refreshGraphs() {
    QString kind = QStringLiteral("none"), curve, aux;
    QVariantList nodes;
    QVariantMap threshold;
    const api::PluginInfo* p = panel_insert_ == kNoId ? nullptr : ctl_.plugin_of(panel_insert_);
    GraphKind k = GraphKind::None;
    // A banded plug-in's response curve is drawn by the band strip, not here.
    const api::PluginCurveInfo* c = p != nullptr && !band_layout_usable(*p) ? graph_curve(*p, k) : nullptr;
    if (c != nullptr) {
        curve = q(c->id);
        switch (k) {
            case GraphKind::Frequency: kind = QStringLiteral("frequency"); break;
            case GraphKind::Shape: kind = QStringLiteral("shape"); break;
            case GraphKind::Decay: kind = QStringLiteral("decay"); break;
            default: kind = QStringLiteral("transfer"); break;
        }
        if (const api::PluginCurveInfo* a = graph_aux_curve(*p, k, *c)) aux = q(a->id);
    }
    if (k == GraphKind::Frequency) {
        for (const GraphBand& b : panel_bands(*p, c->id)) {
            const float on = b.on != nullptr ? ctl_.value(panel_insert_, *b.on) : 1.0f;
            const float byp = b.bypass != nullptr ? ctl_.value(panel_insert_, *b.bypass) : 0.0f;
            QVariantMap n;
            n.insert(QStringLiteral("number"), b.number);
            n.insert(QStringLiteral("name"), q(b.name));
            n.insert(QStringLiteral("label"), q(band_tag(b.name, b.number)));
            n.insert(QStringLiteral("freq"), static_cast<qreal>(ctl_.value(panel_insert_, *b.freq)));
            n.insert(QStringLiteral("fMin"), static_cast<qreal>(b.freq->min));
            n.insert(QStringLiteral("fMax"), static_cast<qreal>(b.freq->max));
            n.insert(QStringLiteral("hasGain"), b.gain != nullptr);
            const ParamInUse gain = b.gain != nullptr ? param_in_use(ctl_, panel_insert_, *p, *b.gain) : ParamInUse{};
            n.insert(QStringLiteral("gain"), static_cast<qreal>(gain.value));
            n.insert(QStringLiteral("gMin"), b.gain != nullptr ? static_cast<qreal>(gain.param.min) : 0.0);
            n.insert(QStringLiteral("gMax"), b.gain != nullptr ? static_cast<qreal>(gain.param.max) : 0.0);
            n.insert(QStringLiteral("hasQ"), b.q != nullptr);
            n.insert(QStringLiteral("q"), b.q != nullptr ? static_cast<qreal>(param_in_use(ctl_, panel_insert_, *p, *b.q).value) : 0.0);
            n.insert(QStringLiteral("hasOn"), b.on != nullptr || b.bypass != nullptr);
            n.insert(QStringLiteral("bypassed"), band_bypassed(b, on, byp));
            // Said only where it is not the whole signal: the curve cannot show it.
            const api::PluginParam* place = band_sibling(*p, *b.freq, "_place");
            const auto at = place != nullptr ? std::lround(ctl_.value(panel_insert_, *place)) : 0L;
            const bool named = at > 0 && static_cast<std::size_t>(at) < place->labels.size();
            n.insert(QStringLiteral("place"), named ? q(place->labels[static_cast<std::size_t>(at)]) : QString());
            // Named only for a band that is dynamic now: a range of 0 moves nothing.
            const api::PluginParam* range = band_sibling(*p, *b.freq, "_range");
            const float reach = range != nullptr ? ctl_.value(panel_insert_, *range) : 0.0f;
            n.insert(QStringLiteral("dynMeter"), reach != 0.0f ? band_meter(*p, *b.freq, "_dyn") : QString());
            n.insert(QStringLiteral("range"), static_cast<qreal>(reach));
            n.insert(QStringLiteral("levelMeter"), band_meter(*p, *b.freq, "_level"));
            const api::PluginParam* thr = band_sibling(*p, *b.freq, "_threshold");
            n.insert(QStringLiteral("hasThreshold"), thr != nullptr);
            if (thr != nullptr) {
                n.insert(QStringLiteral("threshold"), static_cast<qreal>(ctl_.value(panel_insert_, *thr)));
                n.insert(QStringLiteral("thresholdMin"), static_cast<qreal>(thr->min));
                n.insert(QStringLiteral("thresholdMax"), static_cast<qreal>(thr->max));
            }
            nodes << n;
        }
    } else if (k == GraphKind::Transfer) {
        const GraphThreshold t = panel_threshold(*p);
        threshold.insert(QStringLiteral("available"), t.threshold != nullptr);
        if (t.threshold != nullptr) {
            threshold.insert(QStringLiteral("value"), static_cast<qreal>(ctl_.value(panel_insert_, *t.threshold)));
            threshold.insert(QStringLiteral("min"), static_cast<qreal>(t.threshold->min));
            threshold.insert(QStringLiteral("max"), static_cast<qreal>(t.threshold->max));
        }
        threshold.insert(QStringLiteral("kneeAvailable"), t.knee != nullptr);
        if (t.knee != nullptr) threshold.insert(QStringLiteral("knee"), static_cast<qreal>(ctl_.value(panel_insert_, *t.knee)));
    }
    const bool changed = kind != graph_kind_ || curve != graph_curve_ || aux != graph_aux_ || nodes != graph_nodes_ ||
                         threshold != graph_threshold_;
    graph_kind_ = kind;
    graph_curve_ = curve;
    graph_aux_ = aux;
    graph_nodes_ = nodes;
    graph_threshold_ = threshold;
    syncGraphWatch();
    if (changed) emit graphLayoutChanged();
}

// The sections the views draw besides the curve: the latest frame's spectrum
// and gain-reduction history, and the meters by what they mean. Nothing for
// a frame that is not there: a view says "no data", it never draws zeros.
bool InsertModel::refreshGraphData(const api::PluginTelemetry* f, const api::PluginInfo* p) {
    // A frame that carries no nodes (the host publishes them only when they
    // change) keeps the handles the plugin last sent for this insert; they
    // are dropped when another insert opens, never by a quiet frame.
    if (f != nullptr && panel_insert_ != kNoId) {
        const bool other = graph_wire_insert_ != panel_insert_;
        const bool adopt = other || (!f->nodes.empty() && !same_handles(f->nodes, graph_wire_nodes_));
        if (adopt) {
            graph_wire_insert_ = panel_insert_;
            graph_wire_nodes_ = f->nodes;
            refreshGraphs();
        }
    }
    QVariantMap d;
    d.insert(QStringLiteral("live"), f != nullptr);
    if (f != nullptr && p != nullptr) {
        d.insert(QStringLiteral("spectrumPre"), floats(f->spectrum_pre));
        d.insert(QStringLiteral("spectrumPost"), floats(f->spectrum_post));
        d.insert(QStringLiteral("grHistory"), floats(f->gr_history));
        QVariantMap other;
        for (std::size_t i = 0; i < p->meters.size() && i < f->meters.size(); ++i) {
            if ((f->meter_mask & (1u << i)) == 0) continue;
            const qreal v = static_cast<qreal>(f->meters[i]);
            switch (static_cast<api::PluginMeterKind>(p->meters[i].kind)) {
                case api::PluginMeterKind::GainReduction:
                    d.insert(QStringLiteral("hasGr"), true);
                    d.insert(QStringLiteral("gr"), v);
                    break;
                case api::PluginMeterKind::InputLevel:
                    d.insert(QStringLiteral("hasIn"), true);
                    d.insert(QStringLiteral("in"), v);
                    break;
                case api::PluginMeterKind::OutputLevel:
                    d.insert(QStringLiteral("hasOut"), true);
                    d.insert(QStringLiteral("out"), v);
                    break;
                case api::PluginMeterKind::Other: other.insert(q(p->meters[i].id), v); break;
            }
        }
        d.insert(QStringLiteral("other"), other);
    }
    if (d == graph_data_) return false;
    graph_data_ = d;
    return true;
}

bool InsertModel::find_band(int number, GraphBand& out) const {
    const api::PluginInfo* p = panel_insert_ == kNoId ? nullptr : ctl_.plugin_of(panel_insert_);
    GraphKind k = GraphKind::None;
    const api::PluginCurveInfo* c = p != nullptr ? graph_curve(*p, k) : nullptr;
    if (c == nullptr || k != GraphKind::Frequency) return false;
    for (const GraphBand& b : panel_bands(*p, c->id)) {
        if (b.number != number) continue;
        out = b;
        return true;
    }
    return false;
}

bool InsertModel::set_graph_param(const api::PluginParam& p, float value) {
    // A handle stops where the sound does, as the knob.
    if (const api::PluginInfo* plugin = ctl_.plugin_of(panel_insert_)) {
        const ParamInUse in_use = param_in_use(ctl_, panel_insert_, *plugin, p);
        if (in_use.narrowed) value = std::clamp(value, in_use.param.min, in_use.param.max);
    }
    std::string why;
    const bool ok = ctl_.param_set(panel_insert_, p.key, value, why);
    if (!ok) report(false, why);
    return ok;
}

void InsertModel::graphNodeMove(int number, qreal hz, qreal db) {
    GraphBand b;
    if (!find_band(number, b) || !std::isfinite(hz) || !std::isfinite(db)) return;
    set_graph_param(*b.freq, static_cast<float>(hz));
    if (b.gain != nullptr) set_graph_param(*b.gain, static_cast<float>(db));
    refreshPanel();
}

void InsertModel::graphNodeEnd() {
    if (panel_insert_ == kNoId || !ctl_.gesture_running()) return;
    paramEnd();
}

void InsertModel::graphNodeWheel(int number, int steps) {
    GraphBand b;
    if (!find_band(number, b) || b.q == nullptr || steps == 0) return;
    const api::PluginInfo* p = ctl_.plugin_of(panel_insert_);
    const double q_now = std::max(1e-3, static_cast<double>(param_in_use(ctl_, panel_insert_, *p, *b.q).value));
    set_graph_param(*b.q, static_cast<float>(q_now * std::pow(2.0, kQStepOctaves * steps)));
    graphNodeEnd();
    refreshPanel();
}

void InsertModel::graphNodeToggle(int number) {
    GraphBand b;
    if (!find_band(number, b)) return;
    // One switch decides: the "on" one wins when a plugin has both.
    const api::PluginParam* s = b.on != nullptr ? b.on : b.bypass;
    if (s == nullptr) return;
    set_graph_param(*s, ctl_.value(panel_insert_, *s) > s->min + (s->max - s->min) * 0.5f ? s->min : s->max);
    graphNodeEnd();
    refreshPanel();
}

void InsertModel::graphNodeReset(int number) {
    GraphBand b;
    if (!find_band(number, b)) return;
    set_graph_param(*b.freq, b.freq->default_value);
    if (b.gain != nullptr) set_graph_param(*b.gain, b.gain->default_value);
    if (b.q != nullptr) set_graph_param(*b.q, b.q->default_value);
    graphNodeEnd();
    refreshPanel();
}

void InsertModel::graphThresholdMove(qreal db, bool fine) {
    const api::PluginInfo* p = panel_insert_ == kNoId ? nullptr : ctl_.plugin_of(panel_insert_);
    if (p == nullptr || !std::isfinite(db)) return;
    const GraphThreshold t = panel_threshold(*p);
    if (t.threshold == nullptr) return;
    set_graph_param(*t.threshold, snap_threshold(*t.threshold, static_cast<float>(db), fine));
    refreshPanel();
}

}  // namespace sonora::ui
