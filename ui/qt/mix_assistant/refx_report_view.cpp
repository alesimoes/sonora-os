// SPDX-License-Identifier: GPL-3.0-or-later
#include "refx_report_view.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVariantMap>
#include <cmath>

namespace sonora::ui {
namespace {

struct Named {
    const char* key;
    const char* label;
};
constexpr Named kGrades[] = {{"exact", "Exact"},
                             {"matched", "Matched"},
                             {"approximate", "Approximate"},
                             {"not_reached", "Not reached"}};
constexpr Named kKinds[] = {{"reverb", "Reverb"},         {"delay", "Delay"},
                            {"modulation", "Modulation"}, {"width", "Width"},
                            {"dynamics", "Dynamics"},     {"saturation", "Saturation"},
                            {"eq", "EQ"},                 {"density", "Density"}};
constexpr Named kRoles[] = {{"drums", "Drums"},   {"kick", "Kick"},   {"snare", "Snare"},
                            {"toms", "Toms"},     {"cymbals", "Cymbals"}, {"bass", "Bass"},
                            {"vocal", "Vocal"},   {"guitar", "Guitar"}, {"keys", "Keys"},
                            {"other", "Other"}};

template <std::size_t N>
bool label_of(const Named (&table)[N], const QString& key, QString& label) {
    for (const Named& n : table)
        if (key == QLatin1String(n.key)) {
            label = QLatin1String(n.label);
            return true;
        }
    return false;
}

bool fail(QString& error, const QString& what) {
    error = QStringLiteral("This is not a usable reference report: ") + what + QLatin1Char('.');
    return false;
}

QString duration_text(double s) {
    const int total = static_cast<int>(std::lround(s));
    return QStringLiteral("%1:%2").arg(total / 60).arg(total % 60, 2, 10, QLatin1Char('0'));
}

QString reference_line(const QJsonObject& ref) {
    QStringList parts;
    const double dur = ref.value(QStringLiteral("duration_s")).toDouble();
    const double sr = ref.value(QStringLiteral("sample_rate")).toDouble();
    const double bpm = ref.value(QStringLiteral("tempo_bpm")).toDouble();
    if (dur > 0) parts << duration_text(dur);
    if (sr > 0) parts << QStringLiteral("%1 Hz").arg(static_cast<long long>(sr));
    if (bpm > 0) parts << QStringLiteral("%1 BPM").arg(bpm, 0, 'f', 0);
    return parts.join(QStringLiteral(", "));
}

bool parse_row(const QJsonObject& e, RefxRowView& row, QString& error) {
    const QString kind = e.value(QStringLiteral("kind")).toString();
    const QString grade = e.value(QStringLiteral("grade")).toString();
    if (!label_of(kKinds, kind, row.kind)) return fail(error, QStringLiteral("unknown effect '%1'").arg(kind));
    if (!label_of(kGrades, grade, row.grade)) return fail(error, QStringLiteral("unknown grade '%1'").arg(grade));
    row.grade_key = grade;
    row.reason = e.value(QStringLiteral("reason")).toString();
    QStringList values;
    for (const QJsonValue& p : e.value(QStringLiteral("params")).toArray()) {
        const QJsonObject po = p.toObject();
        values << refx_param_text(po.value(QStringLiteral("id")).toString(),
                                  po.value(QStringLiteral("value")).toDouble());
    }
    row.value = values.join(QStringLiteral(", "));
    return true;
}

}  // namespace

QString refx_param_text(const QString& id, double value) {
    QString name = id;
    QString unit;
    // The unit is the suffix the descriptor names carry: decay_s_1k, wet_db.
    static const struct { const char* tag; const char* unit; } kUnits[] = {
        {"_db", " dB"}, {"_ms", " ms"}, {"_hz", " Hz"}, {"_bpm", " BPM"}, {"_s", " s"}};
    for (const auto& u : kUnits) {
        const QString tag = QLatin1String(u.tag);
        const int at = name.indexOf(tag);
        if (at <= 0) continue;
        const int end = at + tag.size();
        if (end != name.size() && name.at(end) != QLatin1Char('_')) continue;
        unit = QLatin1String(u.unit);
        name.remove(at, tag.size());
        break;
    }
    name.replace(QLatin1Char('_'), QLatin1Char(' '));
    return QStringLiteral("%1: %2%3").arg(name).arg(value, 0, 'f', 2).arg(unit);
}

bool parse_refx_view(const QByteArray& json, RefxReportView& out, QString& error) {
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &pe);
    if (doc.isNull() || !doc.isObject()) return fail(error, QStringLiteral("the text is not JSON"));
    const QJsonObject root = doc.object();
    const QString format = root.value(QStringLiteral("format")).toString();
    if (format != QLatin1String("sonora.refx/1"))
        return fail(error, QStringLiteral("format '%1' is not sonora.refx/1").arg(format));
    RefxReportView view;
    const QJsonObject sep = root.value(QStringLiteral("separation")).toObject();
    view.separation_model = sep.value(QStringLiteral("model")).toString();
    view.non_commercial = sep.value(QStringLiteral("non_commercial")).toBool();
    view.reference_line = reference_line(root.value(QStringLiteral("reference")).toObject());
    view.reference_sha256 = root.value(QStringLiteral("reference")).toObject().value(QStringLiteral("sha256")).toString();
    view.lossy_source = root.value(QStringLiteral("source")).toObject().value(QStringLiteral("kind")).toString() ==
                        QLatin1String("online_lossy");
    for (const QJsonValue& sv : root.value(QStringLiteral("stems")).toArray()) {
        const QJsonObject so = sv.toObject();
        RefxStemView stem;
        const QString role = so.value(QStringLiteral("role")).toString();
        if (!label_of(kRoles, role, stem.role)) return fail(error, QStringLiteral("unknown stem '%1'").arg(role));
        for (const QJsonValue& ev : so.value(QStringLiteral("effects")).toArray()) {
            RefxRowView row;
            if (!parse_row(ev.toObject(), row, error)) return false;
            if (row.grade_key == QLatin1String("exact"))
                return fail(error, QStringLiteral("it claims Exact for a stem separated from a mix"));
            stem.rows.push_back(row);
        }
        view.stems.push_back(stem);
    }
    for (const QJsonValue& u : root.value(QStringLiteral("unreached")).toArray())
        view.unreached << u.toString();
    out = view;
    return true;
}

QVariantList refx_stems_variant(const RefxReportView& view) {
    QVariantList stems;
    for (const RefxStemView& s : view.stems) {
        QVariantList rows;
        for (const RefxRowView& r : s.rows) {
            QVariantMap m;
            m.insert(QStringLiteral("kind"), r.kind);
            m.insert(QStringLiteral("value"), r.value);
            m.insert(QStringLiteral("grade"), r.grade);
            m.insert(QStringLiteral("gradeKey"), r.grade_key);
            m.insert(QStringLiteral("reason"), r.reason);
            rows.push_back(m);
        }
        QVariantMap sm;
        sm.insert(QStringLiteral("role"), s.role);
        sm.insert(QStringLiteral("rows"), rows);
        stems.push_back(sm);
    }
    return stems;
}

}  // namespace sonora::ui
