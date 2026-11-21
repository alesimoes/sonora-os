// SPDX-License-Identifier: GPL-3.0-or-later
#include "insert_model.h"
#include "pdc_text.h"
#include "plugin_groups.h"

#include <QLocale>

#include <algorithm>
#include <chrono>

#include "session_model.h"

namespace sonora::ui {

using namespace model;

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

QVariantMap slot_map(const SlotView& v, int slot) {
    QVariantMap m;
    m.insert(QStringLiteral("present"), v.present);
    m.insert(QStringLiteral("letter"), q(slot_letter(slot)));
    m.insert(QStringLiteral("name"), q(v.name));
    m.insert(QStringLiteral("active"), v.active);
    m.insert(QStringLiteral("bypass"), v.bypass);
    m.insert(QStringLiteral("faulted"), v.faulted);
    m.insert(QStringLiteral("missing"), v.missing);
    m.insert(QStringLiteral("restarting"), v.restarting);
    m.insert(QStringLiteral("running"), v.running);
    m.insert(QStringLiteral("fault"), q(v.fault));
    m.insert(QStringLiteral("touchesUnmapped"), static_cast<qreal>(v.touches_unmapped));
    m.insert(QStringLiteral("touchesNote"),
             v.touches_unmapped == 0
                 ? QString()
                 : QStringLiteral("%1 parameter touches not mapped: the move was not recorded")
                       .arg(v.touches_unmapped));
    return m;
}

// Ids travel to QML as text: a 64-bit id does not fit a JS number.
QVariantMap with_key(QVariantMap m, const KeyView& k) {
    m.insert(QStringLiteral("keyCapable"), k.capable);
    m.insert(QStringLiteral("keyBus"), QString::number(k.bus));
    m.insert(QStringLiteral("keyMissing"), k.missing);
    m.insert(QStringLiteral("keyName"), q(k.name));
    return m;
}

const char* format_name(api::PluginFormat f) {
    return f == api::PluginFormat::Vst3 ? "VST3" : "LV2";
}

// ADR-0017 Y2: a Windows build running under Wine through yabridge is
// validated by its deadline, not the buffer trap, and costs a hop per
// block, so the operator is told which plug-ins those are.
QString runs_under(api::PluginBridge b) {
    return b == api::PluginBridge::Yabridge ? QStringLiteral("Windows (Wine)") : QString();
}

QString control_name(ParamControl c) {
    switch (c) {
        case ParamControl::Toggle: return QStringLiteral("toggle");
        case ParamControl::Choices: return QStringLiteral("choices");
        case ParamControl::Knob: break;
    }
    return QStringLiteral("knob");
}

QString channels_name(uint32_t n) {
    return n == 1 ? QStringLiteral("Mono") : n == 2 ? QStringLiteral("Stereo")
                                                    : QStringLiteral("%1 ch").arg(n);
}

}  // namespace

InsertModel::InsertModel(TimelineDocument& doc, SessionModel& session, QObject* parent)
    : QObject(parent), ctl_(doc), session_(session) {
    // Every document change reaches the windows through SessionModel's
    // signals; the slots follow the same ones.
    connect(&session_, &SessionModel::mixChanged, this, [this]() {
        refresh();
        refreshPanel();
    });
    // The editor banner is the panel's insert's.
    connect(this, &InsertModel::panelChanged, this, &InsertModel::editorChanged);
    refresh();
}

bool InsertModel::report(bool ok, const std::string& why) {
    session_.reportEdit(ok, why);
    refresh();
    refreshPanel();
    return ok;
}

void InsertModel::onCatalog(const api::PluginCatalog& c) {
    ctl_.set_catalog(c);
    refresh();
    refreshPanel();
    emit browserChanged();
}

void InsertModel::onFault(uint64_t insert, const std::string& text) {
    if (!ctl_.set_fault(insert, text)) return;
    refresh();
    refreshPanel();
}

void InsertModel::onFrame(const EngineFrame& f, bool alive) {
    // A frame stream that stopped is noticed here, on the state block's
    // beat: no telemetry arriving is the very thing that cannot call in.
    refreshTelemetry();
    if (!ctl_.set_frame(f, alive)) return;
    refresh();
    refreshPanel();
}

void InsertModel::onLinkReplaced() {
    ctl_.clear_faults();
    // The new connection replays the editors that stand.
    editor_.reset();
    emit editorChanged();
    // The new connection's engine is another run: its frames start afresh.
    ctl_.clear_telemetry();
    ctl_.compare_reset();
    // ... and has watched nothing yet.
    graph_watch_.link_replaced();
    refreshTelemetry();
    emit compareChanged();
    refresh();
    refreshPanel();
}

void InsertModel::refresh() {
    ctl_.prune_inserts();
    QVariantList strips;
    // The tracks, then each aux return, then the Master (ADR-0244).
    const int n = ctl_.strip_count();
    for (int t = 0; t < n; ++t) {
        QVariantList cells;
        for (int s = 0; s < static_cast<int>(kInsertSlots); ++s) {
            cells << with_key(slot_map(ctl_.slot(t, s), s), key_.view(t, s));
        }
        QVariantMap strip;
        const int64_t latency = ctl_.track_latency(t);
        strip.insert(QStringLiteral("slots"), cells);
        strip.insert(QStringLiteral("latency"), static_cast<qreal>(latency));
        strip.insert(QStringLiteral("latencyText"), latencyText(static_cast<qreal>(latency)));
        const StripPdc pdc = strip_pdc(latency, ctl_.compensation(), ctl_.snapshot().settings.sample_rate);
        strip.insert(QStringLiteral("pdcText"), QString::fromStdString(pdc.text));
        strip.insert(QStringLiteral("pdcNote"), QString::fromStdString(pdc.note));
        const uint32_t lost = ctl_.track_touches_lost(t);
        strip.insert(QStringLiteral("touchesLost"), static_cast<qreal>(lost));
        strip.insert(QStringLiteral("touchesLostText"),
                     lost == 0 ? QString() : QStringLiteral("lost %1").arg(lost));
        strip.insert(QStringLiteral("touchesLostNote"),
                     lost == 0 ? QString()
                               : QStringLiteral("%1 plug-in touches lost on the way from the host").arg(lost));
        strips << strip;
    }
    // Re-published only when something shown changed: the state block
    // arrives at 15 Hz and is nearly always the same.
    const QVariantMap summary{{QStringLiteral("compensation"), compensationText()},
                              {QStringLiteral("short"), compensationShort()},
                              {QStringLiteral("disabled"), pluginsDisabled()},
                              {QStringLiteral("catalog"), hasCatalog()}};
    const bool same = strips == strips_ && summary == summary_;
    strips_ = std::move(strips);
    summary_ = summary;
    if (!same) emit changed();
}

QStringList InsertModel::categories() const {
    QStringList out;
    for (const std::string& c : ctl_.categories(browser_track_, show_all_formats_)) out << q(c);
    return out;
}

void InsertModel::setShowAllFormats(bool on) {
    if (on == show_all_formats_) return;
    show_all_formats_ = on;
    emit browserChanged();
}

QString InsertModel::latencyText(qreal frames) const {
    if (frames < 0) return QStringLiteral("dly –");
    return QStringLiteral("dly %1").arg(static_cast<qint64>(frames));
}

QString InsertModel::compensationText() const {
    const int64_t c = ctl_.compensation();
    if (c < 0) return QStringLiteral("Delay compensation: no engine data");
    const uint32_t rate = ctl_.snapshot().settings.sample_rate;
    const double ms = rate > 0 ? static_cast<double>(c) * 1000.0 / rate : 0.0;
    QString text = QStringLiteral("Delay compensation %1 samples (%2 ms)")
                       .arg(QLocale::c().toString(static_cast<qlonglong>(c)))
                       .arg(ms, 0, 'f', 1);
    const int64_t s = ctl_.compensation_shortfall();
    if (s > 0) {
        text += QStringLiteral(", %1 samples short: the inserts need more than the maximum")
                    .arg(QLocale::c().toString(static_cast<qlonglong>(s)));
    }
    return text;
}

// --- slots ---

void InsertModel::slotClicked(int track, int slot, int modifiers) {
    const SlotView v = ctl_.slot(track, slot);
    if (!v.present) {
        openBrowser(track, slot);
        return;
    }
    // Pro Tools' gestures under every key-map profile: the key-map format
    // has no mouse section yet (BACKLOG, insert-slot mouse gestures).
    const bool ctrl = (modifiers & Qt::ControlModifier) != 0;
    const bool start = (modifiers & Qt::MetaModifier) != 0;
    std::string why;
    if (ctrl && start) {
        report(ctl_.set_active(track, slot, !v.active, why), why);
    } else if (ctrl) {
        report(ctl_.toggle_bypass(track, slot, why), why);
    } else {
        openPanel(track, slot);
    }
}

void InsertModel::dropInsert(int ft, int fs, int tt, int ts, bool copy) {
    std::string why;
    if (!copy) {
        report(ctl_.move(ft, fs, tt, ts, why), why);
        return;
    }
    ctl_.copy(ft, fs, tt, ts, [this](bool ok, const std::string& text) {
        report(ok, ok ? std::string() : text);
        if (ok && !text.empty()) emit session_.notice(q(text));
    });
}

void InsertModel::toggleBypass(int track, int slot) {
    std::string why;
    report(ctl_.toggle_bypass(track, slot, why), why);
}

void InsertModel::setActive(int track, int slot, bool active) {
    std::string why;
    report(ctl_.set_active(track, slot, active, why), why);
}

void InsertModel::remove(int track, int slot) {
    std::string why;
    report(ctl_.remove(track, slot, why), why);
}

void InsertModel::setKey(int track, int slot, const QString& busId) {
    std::string why;
    const bool ok = key_.set(track, slot, busId.toULongLong(), why);
    // Held, not the status line: the operator must see a loop refused.
    session_.reportRouting(ok, why);
    refresh();
}

QVariantList InsertModel::keyChoices(int track, int slot) const {
    QVariantList out;
    for (const KeyChoice& c : key_.choices(track, slot)) {
        out << QVariantMap{{QStringLiteral("bus"), QString::number(c.bus)},
                           {QStringLiteral("name"), q(c.name)},
                           {QStringLiteral("current"), c.current}};
    }
    return out;
}

// --- the chooser ---

QVariantList InsertModel::browse(const QString& category, const QString& search) const {
    QVariantList out;
    for (const int i : ctl_.browse(category.toStdString(), search.toStdString(), browser_track_,
                              show_all_formats_)) {
        const api::PluginInfo& p = ctl_.plugins()[static_cast<std::size_t>(i)];
        QVariantMap m;
        m.insert(QStringLiteral("index"), i);
        m.insert(QStringLiteral("name"), q(p.name));
        m.insert(QStringLiteral("vendor"), q(p.vendor));
        m.insert(QStringLiteral("format"), QString::fromLatin1(format_name(p.format)));
        m.insert(QStringLiteral("channels"), channels_name(p.inputs));
        m.insert(QStringLiteral("host"), runs_under(p.bridge));
        QStringList cats;
        for (const std::string& c : p.categories) {
            if (c != "Fx") cats << q(c);
        }
        m.insert(QStringLiteral("category"), cats.join(QStringLiteral(" / ")));
        m.insert(QStringLiteral("group"), q(group_of(p)));
        m.insert(QStringLiteral("refusal"), q(ctl_.refusal(i, browser_track_)));
        out << m;
    }
    return out;
}

QString InsertModel::browserTitle() const {
    if (browser_track_ < 0) return {};
    const QString track = q(ctl_.strip_name(browser_track_));
    return QStringLiteral("%1 · Insert %2%3")
        .arg(track, q(slot_letter(browser_slot_)),
             browser_replaces_ ? QStringLiteral(" · replace") : QString());
}

void InsertModel::openBrowser(int track, int slot) {
    if (track < 0 || track >= ctl_.strip_count() || slot < 0 ||
        slot >= static_cast<int>(kInsertSlots)) {
        return;
    }
    browser_track_ = track;
    browser_slot_ = slot;
    browser_replaces_ = ctl_.slot(track, slot).present;
    show_all_formats_ = false;
    emit browserChanged();
}

void InsertModel::closeBrowser() {
    if (browser_track_ < 0) return;
    browser_track_ = browser_slot_ = -1;
    browser_replaces_ = false;
    show_all_formats_ = false;
    emit browserChanged();
}

bool InsertModel::choose(int index) {
    if (browser_track_ < 0) return false;
    std::string why;
    const bool ok = browser_replaces_ ? ctl_.replace(browser_track_, browser_slot_, index, why)
                                      : ctl_.add(browser_track_, browser_slot_, index, why);
    report(ok, why);
    if (ok) closeBrowser();
    return ok;
}

// --- the parameter panel ---

void InsertModel::openPanel(int track, int slot) {
    const SlotView v = ctl_.slot(track, slot);
    if (!v.present) return;
    if (panel_insert_ != v.insert) ctl_.compare_reset();
    panel_insert_ = v.insert;
    refreshPanel();
    emit compareChanged();
    emit panelChanged();
}

void InsertModel::closePanel() {
    if (panel_insert_ == kNoId) return;
    std::string why;
    if (ctl_.gesture_running()) report(ctl_.param_end(why), why);
    panel_insert_ = kNoId;
    panel_track_ = panel_slot_ = -1;
    // A/B belongs to the panel being open: the two sets are not kept
    // across a close, so they cannot outlive the session they were taken in.
    ctl_.compare_reset();
    refreshTelemetry();
    refreshGraphs();
    emit compareChanged();
    emit panelChanged();
}

void InsertModel::locatePanel() {
    if (panel_insert_ == kNoId) return;
    if (!ctl_.locate(panel_insert_, panel_track_, panel_slot_)) {
        panel_insert_ = kNoId;
        panel_track_ = panel_slot_ = -1;
    }
}

void InsertModel::refreshPanel() {
    const bool was_open = panel_insert_ != kNoId;
    locatePanel();
    if (panel_insert_ == kNoId) {
        refreshGraphs();
        if (was_open) emit panelChanged();
        return;
    }
    const SlotView v = ctl_.slot(panel_track_, panel_slot_);
    const api::PluginInfo* p = ctl_.plugin_of(panel_insert_);
    panel_kind_ = p != nullptr ? q(p->id) : QString();

    QString title = q(v.name);
    QString subtitle = QStringLiteral("%1 · Insert %2")
                           .arg(q(ctl_.strip_name(panel_track_)), q(slot_letter(panel_slot_)));
    if (p != nullptr) {
        subtitle += QStringLiteral(" · %1 %2 · %3")
                        .arg(QString::fromLatin1(format_name(p->format)), q(p->version), q(p->vendor));
        if (p->bridge != api::PluginBridge::None) subtitle += QStringLiteral(" · ") + runs_under(p->bridge);
    }
    if (v.latency_frames > 0) subtitle += QStringLiteral(" · %1 samples").arg(v.latency_frames);

    QVariantList params, sections, meters, curves;
    QVariantMap values;
    QString note;
    int past_cap = 0;
    if (p != nullptr) {
        for (const api::PluginMeterInfo& each : p->meters) {
            QVariantMap m;
            m.insert(QStringLiteral("id"), q(each.id));
            m.insert(QStringLiteral("name"), q(each.name));
            m.insert(QStringLiteral("unit"), q(each.unit));
            const char* kind = "other";
            switch (static_cast<api::PluginMeterKind>(each.kind)) {
                case api::PluginMeterKind::GainReduction: kind = "gain_reduction"; break;
                case api::PluginMeterKind::InputLevel: kind = "input"; break;
                case api::PluginMeterKind::OutputLevel: kind = "output"; break;
                case api::PluginMeterKind::Other: break;
            }
            m.insert(QStringLiteral("kind"), QLatin1String(kind));
            m.insert(QStringLiteral("min"), static_cast<qreal>(each.min));
            m.insert(QStringLiteral("max"), static_cast<qreal>(each.max));
            // api::MeterChannel as its number (0 unspecified, 1 mono, 2 left,
            // 3 right): the panel groups level meters by it (ADR-0298).
            m.insert(QStringLiteral("channel"), static_cast<int>(each.channel));
            meters << m;
        }
        for (const api::PluginCurveInfo& each : p->curves) {
            QVariantMap m;
            m.insert(QStringLiteral("id"), q(each.id));
            m.insert(QStringLiteral("name"), q(each.name));
            m.insert(QStringLiteral("xUnit"), q(each.x_unit));
            m.insert(QStringLiteral("yUnit"), q(each.y_unit));
            m.insert(QStringLiteral("xLog"), each.x_log);
            m.insert(QStringLiteral("xMin"), static_cast<qreal>(each.x_min));
            m.insert(QStringLiteral("xMax"), static_cast<qreal>(each.x_max));
            m.insert(QStringLiteral("yMin"), static_cast<qreal>(each.y_min));
            m.insert(QStringLiteral("yMax"), static_cast<qreal>(each.y_max));
            m.insert(QStringLiteral("points"), static_cast<int>(each.points));
            curves << m;
        }
    }
    if (p == nullptr) {
        note = q(v.name) + QStringLiteral(" is not in this engine's catalog, so its parameters are "
                                          "unknown here. Its saved values are kept as they are.");
    } else {
        for (const api::PluginParam& each : p->params) {
            if ((each.flags & api::kParamPastCap) != 0) {
                ++past_cap;
                continue;
            }
            const float value = ctl_.value(panel_insert_, each);
            const int step = param_step(each, value);
            // The plugin's own say (ADR-0057) over the generic rule, where
            // the parameter can take it: a switch needs two steps and a
            // choice at least two, which the catalog already guarantees.
            ParamControl control = param_control(each);
            QString control_text = control_name(control);
            switch (static_cast<api::PluginWidget>(each.widget)) {
                case api::PluginWidget::Knob: control_text = QStringLiteral("knob"); break;
                case api::PluginWidget::Fader: control_text = QStringLiteral("fader"); break;
                case api::PluginWidget::Switch: control_text = QStringLiteral("toggle"); break;
                case api::PluginWidget::Choice: control_text = QStringLiteral("choices"); break;
                case api::PluginWidget::Auto: break;
            }
            int steps = 0;
            QStringList labels;
            std::vector<std::string> label_text;
            if (step >= 0) {
                steps = static_cast<int>(each.steps >= 2 ? each.steps : 2);
                // A knob shows its step's text as its value; only a row
                // of choices draws every label.
                for (int i = 0; (control_text == QLatin1String("toggle") || control_text == QLatin1String("choices")) &&
                                i < steps;
                     ++i) {
                    label_text.push_back(param_text(*p, each, param_step_value(each, i)));
                    labels << q(label_text.back());
                }
            }
            QVariantMap m;
            m.insert(QStringLiteral("key"), q(each.key));
            m.insert(QStringLiteral("name"), q(each.name));
            m.insert(QStringLiteral("control"), control_text);
            m.insert(QStringLiteral("steps"), steps);
            m.insert(QStringLiteral("labels"), labels);
            m.insert(QStringLiteral("choiceStyle"),
                     QString::fromLatin1(choice_style_name(choose_choice_style(label_text, steps))));
            m.insert(QStringLiteral("origin"), param_origin(each));
            m.insert(QStringLiteral("defaultPosition"), param_position(each, each.default_value));
            m.insert(QStringLiteral("section"), q(each.section));
            m.insert(QStringLiteral("unit"), q(each.unit));
            m.insert(QStringLiteral("curveSource"), q(each.curve_source));
            m.insert(QStringLiteral("automated"), ctl_.has_lane(panel_insert_, each.key));
            params << m;
            bool placed = false;
            for (QVariant& s : sections) {
                QVariantMap sm = s.toMap();
                if (sm.value(QStringLiteral("name")).toString() != m.value(QStringLiteral("section")).toString()) {
                    continue;
                }
                QVariantList in = sm.value(QStringLiteral("params")).toList();
                in << m;
                sm.insert(QStringLiteral("params"), in);
                s = sm;
                placed = true;
                break;
            }
            if (!placed) {
                QVariantMap sm;
                sm.insert(QStringLiteral("name"), m.value(QStringLiteral("section")));
                sm.insert(QStringLiteral("params"), QVariantList{m});
                sections << sm;
            }

            QVariantMap now;
            now.insert(QStringLiteral("text"), q(param_text(*p, each, value)));
            now.insert(QStringLiteral("position"), param_position(each, value));
            now.insert(QStringLiteral("step"), step);
            values.insert(q(each.key), now);
        }
        if (params.isEmpty() && past_cap == 0) note = QStringLiteral("This plugin has no parameters.");
        if (past_cap > 0) {
            note = QStringLiteral("%1 more parameters are past what one chain can automate; they "
                                  "are kept in the plugin's own state.")
                       .arg(past_cap);
        }
    }
    const QVariantMap info = slot_map(v, panel_slot_);
    if (values != panel_values_) {
        panel_values_ = values;
        emit panelValuesChanged();
    }
    refreshTelemetry();
    refreshGraphs();
    if (title == panel_title_ && subtitle == panel_subtitle_ && params == panel_params_ &&
        note == panel_note_ && info == panel_slot_info_ && meters == panel_meters_ &&
        curves == panel_curves_ && was_open) {
        return;
    }
    panel_title_ = title;
    panel_subtitle_ = subtitle;
    panel_params_ = params;
    panel_sections_ = sections;
    panel_meters_ = meters;
    panel_curves_ = curves;
    panel_note_ = note;
    panel_slot_info_ = info;
    emit panelChanged();
}

void InsertModel::onTelemetry(const api::PluginTelemetry& t) {
    const uint64_t now = now_ns_ ? now_ns_()
                                 : static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                                             std::chrono::steady_clock::now().time_since_epoch())
                                                             .count());
    if (!ctl_.set_telemetry(t, now)) return;
    if (t.insert == panel_insert_) refreshTelemetry();
}

void InsertModel::refreshTelemetry() {
    QVariantMap meter_values, curve_data;
    QString state = QStringLiteral("none");
    const api::PluginTelemetry* graph_frame = nullptr;
    const api::PluginInfo* p = panel_insert_ == kNoId ? nullptr : ctl_.plugin_of(panel_insert_);
    if (p != nullptr && (!p->meters.empty() || !p->curves.empty())) {
        const uint64_t now = now_ns_ ? now_ns_()
                                     : static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                                                 std::chrono::steady_clock::now().time_since_epoch())
                                                                 .count());
        bool ever = false;
        const api::PluginTelemetry* f = ctl_.telemetry(panel_insert_, now, &ever);
        graph_frame = f;
        state = f != nullptr ? QStringLiteral("live") : ever ? QStringLiteral("stopped") : QStringLiteral("waiting");
        for (std::size_t i = 0; i < p->meters.size(); ++i) {
            const api::PluginMeterInfo& info = p->meters[i];
            QVariantMap v;
            const bool valid = f != nullptr && i < f->meters.size() && (f->meter_mask & (1u << i)) != 0;
            v.insert(QStringLiteral("valid"), valid);
            if (valid) {
                const float value = f->meters[i];
                const float span = info.max - info.min;
                const float fraction = span > 0.0f ? std::clamp((value - info.min) / span, 0.0f, 1.0f) : 0.0f;
                v.insert(QStringLiteral("value"), static_cast<qreal>(value));
                v.insert(QStringLiteral("fraction"), static_cast<qreal>(fraction));
                v.insert(QStringLiteral("text"),
                         QStringLiteral("%1 %2").arg(QLocale::c().toString(static_cast<double>(value), 'f', 1), q(info.unit)).trimmed());
            }
            meter_values.insert(q(info.id), v);
        }
        for (std::size_t i = 0; i < p->curves.size(); ++i) {
            QVariantList points;
            if (f != nullptr && i < f->curves.size()) {
                for (float y : f->curves[i]) points << static_cast<qreal>(y);
            }
            curve_data.insert(q(p->curves[i].id), points);
        }
    }
    const bool graph_moved = refreshGraphData(graph_frame, p);
    if (!graph_moved && meter_values == meter_values_ && curve_data == curve_data_ && state == telemetry_state_) return;
    meter_values_ = meter_values;
    curve_data_ = curve_data;
    telemetry_state_ = state;
    emit telemetryChanged();
}

QString InsertModel::compareSlot() const {
    return panel_insert_ == kNoId ? QStringLiteral("A") : QString(QChar::fromLatin1(ctl_.compare_slot(panel_insert_)));
}

void InsertModel::toggleCompare() {
    if (panel_insert_ == kNoId) return;
    std::string why;
    const bool ok = ctl_.compare_toggle(panel_insert_, why);
    report(ok, why);
    emit compareChanged();
}

void InsertModel::paramBegin() {
    if (panel_insert_ == kNoId) return;
    std::string why;
    if (!ctl_.param_begin(panel_insert_, why)) report(false, why);
}

void InsertModel::paramPosition(const QString& key, qreal position) {
    if (panel_insert_ == kNoId) return;
    const api::PluginInfo* p = ctl_.plugin_of(panel_insert_);
    if (p == nullptr) return;
    for (const api::PluginParam& each : p->params) {
        if (q(each.key) != key) continue;
        std::string why;
        if (!ctl_.param_set(panel_insert_, each.key, param_value_at(each, static_cast<float>(position)),
                            why)) {
            report(false, why);
        }
        refreshPanel();
        return;
    }
}

void InsertModel::paramEnd() {
    std::string why;
    report(ctl_.param_end(why), why);
}

void InsertModel::paramStep(const QString& key, int step) {
    if (panel_insert_ == kNoId) return;
    const api::PluginInfo* p = ctl_.plugin_of(panel_insert_);
    if (p == nullptr) return;
    for (const api::PluginParam& each : p->params) {
        if (q(each.key) != key) continue;
        std::string why;
        // A choice is a gesture of one: the change, then its record.
        const bool ok = ctl_.param_set(panel_insert_, each.key, param_step_value(each, step), why) &&
                        ctl_.param_end(why);
        report(ok, why);
        return;
    }
}

void InsertModel::paramReset(const QString& key) {
    if (panel_insert_ == kNoId) return;
    const api::PluginInfo* p = ctl_.plugin_of(panel_insert_);
    if (p == nullptr) return;
    for (const api::PluginParam& each : p->params) {
        if (q(each.key) != key) continue;
        std::string why;
        const bool ok = ctl_.param_set(panel_insert_, each.key, each.default_value, why) &&
                        ctl_.param_end(why);
        report(ok, why);
        return;
    }
}

}  // namespace sonora::ui
