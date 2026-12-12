// SPDX-License-Identifier: GPL-3.0-or-later
#include "preferences.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStringList>
#include <cstring>

namespace sonora::ui {
namespace {

constexpr int kVersion = 7;   // 1 is still read: its missing keys keep the defaults

template <typename E, std::size_t N>
bool pick(const QJsonObject& o, const char* key, const E (&all)[N], const char* (*name)(E), E& out,
          std::string& why) {
    const QString want = o.value(QString::fromLatin1(key)).toString();
    if (want.isEmpty()) return true;   // not written: the default stays
    for (E e : all) {
        if (want == QString::fromLatin1(name(e))) {
            out = e;
            return true;
        }
    }
    why = std::string("unknown ") + key + " \"" + want.toStdString() + "\"";
    return false;
}

constexpr TimeFormat kFormats[] = {TimeFormat::BarsBeats, TimeFormat::MinSec, TimeFormat::Timecode,
                                   TimeFormat::Samples};
constexpr GridValue kGrids[] = {GridValue::Bar, GridValue::Beat, GridValue::Eighth,
                                GridValue::Sixteenth};
constexpr NudgeValue kNudges[] = {NudgeValue::FollowGrid, NudgeValue::Bar,    NudgeValue::Beat,
                                   NudgeValue::Eighth,     NudgeValue::Sixteenth, NudgeValue::Ms100,
                                   NudgeValue::Ms10,       NudgeValue::Ms1};
constexpr ZoomAnchor kZoomAnchors[] = {ZoomAnchor::Centre, ZoomAnchor::SelectionOrPlayhead};
constexpr TrimMode kTrimModes[] = {TrimMode::Standard, TrimMode::Tce, TrimMode::Loop};
constexpr GrabMode kGrabModes[] = {GrabMode::Time, GrabMode::Separation, GrabMode::Object};
constexpr EditMode kModes[] = {EditMode::Shuffle, EditMode::Slip, EditMode::Spot, EditMode::Grid};

}  // namespace

QString default_preferences_file() {
    const QString env = qEnvironmentVariable("SONORA_PREFERENCES_FILE");
    if (!env.isEmpty()) return env;
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation))
        .filePath(QStringLiteral("sonora/preferences.json"));
}

bool load_preferences(const QString& file, Preferences& out, std::string& why) {
    QFile f(file);
    if (!f.exists()) return true;
    if (!f.open(QIODevice::ReadOnly)) {
        why = "cannot read " + file.toStdString() + ": " + f.errorString().toStdString();
        return false;
    }
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (doc.isNull() || !doc.isObject()) {
        why = file.toStdString() + " is not a preferences file (" +
              err.errorString().toStdString() + ")";
        return false;
    }
    const QJsonObject o = doc.object();
    const int version = o.value(QStringLiteral("version")).toInt(0);
    if (version < 1 || version > kVersion) {
        why = file.toStdString() + " is version " +
              std::to_string(o.value(QStringLiteral("version")).toInt(0)) +
              "; this one reads versions 1 to " + std::to_string(kVersion);
        return false;
    }
    Preferences p = out;
    std::string reason;
    if (!pick(o, "counter", kFormats, time_format_name, p.counter, reason) ||
        !pick(o, "grid", kGrids, grid_value_name, p.grid, reason) ||
        !pick(o, "mode", kModes, edit_mode_name, p.mode, reason) ||
        !pick(o, "nudge", kNudges, nudge_value_name, p.nudge, reason) ||
        !pick(o, "zoom_anchor", kZoomAnchors, zoom_anchor_name, p.zoom_anchor, reason) ||
        !pick(o, "trim_mode", kTrimModes, trim_mode_name, p.trim_mode, reason) ||
        !pick(o, "grab_mode", kGrabModes, grab_mode_name, p.grab_mode, reason)) {
        why = file.toStdString() + ": " + reason;
        return false;
    }
    for (const char* key : {"click_at_start", "count_off_at_start", "reopen_last",
                            "restore_autosave"}) {
        const QJsonValue v = o.value(QString::fromLatin1(key));
        if (!v.isUndefined() && !v.isBool()) {
            why = file.toStdString() + ": " + key + " must be true or false";
            return false;
        }
    }
    const QJsonValue folder = o.value(QStringLiteral("loop_folder"));
    if (!folder.isUndefined() && !folder.isString()) {
        why = file.toStdString() + ": loop_folder must be a path in quotes";
        return false;
    }
    if (folder.isString()) p.loop_folder = folder.toString().toStdString();
    p.click_at_start = o.value(QStringLiteral("click_at_start")).toBool(p.click_at_start);
    p.count_off_at_start =
        o.value(QStringLiteral("count_off_at_start")).toBool(p.count_off_at_start);
    p.reopen_last = o.value(QStringLiteral("reopen_last")).toBool(p.reopen_last);
    p.restore_autosave = o.value(QStringLiteral("restore_autosave")).toBool(p.restore_autosave);
    out = p;
    return true;
}

bool save_preferences(const QString& file, const Preferences& prefs, std::string& why) {
    if (!QDir().mkpath(QFileInfo(file).absolutePath())) {
        why = "cannot create the folder of " + file.toStdString();
        return false;
    }
    QJsonObject o;
    o[QStringLiteral("version")] = kVersion;
    o[QStringLiteral("counter")] = QString::fromLatin1(time_format_name(prefs.counter));
    o[QStringLiteral("grid")] = QString::fromLatin1(grid_value_name(prefs.grid));
    o[QStringLiteral("mode")] = QString::fromLatin1(edit_mode_name(prefs.mode));
    o[QStringLiteral("nudge")] = QString::fromLatin1(nudge_value_name(prefs.nudge));
    o[QStringLiteral("zoom_anchor")] = QString::fromLatin1(zoom_anchor_name(prefs.zoom_anchor));
    o[QStringLiteral("trim_mode")] = QString::fromLatin1(trim_mode_name(prefs.trim_mode));
    o[QStringLiteral("grab_mode")] = QString::fromLatin1(grab_mode_name(prefs.grab_mode));
    o[QStringLiteral("click_at_start")] = prefs.click_at_start;
    o[QStringLiteral("count_off_at_start")] = prefs.count_off_at_start;
    o[QStringLiteral("reopen_last")] = prefs.reopen_last;
    o[QStringLiteral("restore_autosave")] = prefs.restore_autosave;
    o[QStringLiteral("loop_folder")] = QString::fromStdString(prefs.loop_folder);
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly) ||
        f.write(QJsonDocument(o).toJson(QJsonDocument::Indented)) < 0 || !f.commit()) {
        why = "cannot write " + file.toStdString() + ": " + f.errorString().toStdString();
        return false;
    }
    return true;
}

namespace {

// A count as typed, or as shown (the field opens on "60 s", "250 ms",
// "256 frames"); `zero_word` ("off", "none", "default"), when given, is 0.
bool parse_count(const QString& text, const char* zero_word, uint32_t& out) {
    QString t = text.trimmed();
    if (zero_word != nullptr && t.compare(QLatin1String(zero_word), Qt::CaseInsensitive) == 0) {
        out = 0;
        return true;
    }
    for (const char* unit : {"frames", "ms", "s"}) {
        if (t.endsWith(QLatin1String(unit))) {
            t.chop(static_cast<int>(std::strlen(unit)));
            break;
        }
    }
    bool ok = false;
    out = t.trimmed().toUInt(&ok);
    return ok;
}

constexpr char kSystemDefault[] = "system default";
constexpr char kSessionsFolder[] = "sessions folder";

// Shown text and typed text alike: "sessions folder" or nothing is the
// engine's own sessions folder.
std::string record_folder_of(const QString& typed) {
    const QString f = typed.trimmed();
    return f.compare(QLatin1String(kSessionsFolder), Qt::CaseInsensitive) == 0 ? std::string()
                                                                               : f.toStdString();
}

}  // namespace

bool EngineSettingsControls::set(const QString& what, const QString& value) {
    if (!reported_) {
        refuse(QStringLiteral("the engine has not reported its settings yet: nothing was sent"));
        return false;
    }
    api::EngineSettings next = eng_;
    bool ok = true;
    if (what == QLatin1String("device")) {
        const QString d = value.trimmed();
        next.device_id = d.compare(QLatin1String(kSystemDefault), Qt::CaseInsensitive) == 0
                             ? std::string()
                             : d.toStdString();
    } else if (what == QLatin1String("recordfolder")) {
        // Whether it is absolute, and usable, is the engine's to say.
        next.record_folder = record_folder_of(value);
    } else if (what == QLatin1String("autosave")) {
        ok = parse_count(value, "off", next.autosave_interval_s);
    } else if (what == QLatin1String("autosavekeep")) {
        ok = parse_count(value, "none", next.autosave_keep);
    } else if (what == QLatin1String("backups")) {
        ok = parse_count(value, "none", next.backup_count);
    } else if (what == QLatin1String("automatch")) {
        ok = parse_count(value, nullptr, next.automatch_ms);
    } else if (what == QLatin1String("buffer")) {
        ok = parse_count(value, "default", next.buffer_frames);
    } else {
        refuse(QStringLiteral("%1 is not an engine setting").arg(what));
        return false;
    }
    if (!ok) {
        refuse(QStringLiteral("\"%1\" is not a value for %2").arg(value, what));
        return false;
    }
    // The range is the engine's to check: its refusal names the range, and
    // nothing is clamped here either (ADR-0204 amendment, 3).
    // Cleared before sending: a Report may answer within send_() itself, and
    // its refusal must survive.
    if (!refusal_.isEmpty()) {
        refusal_.clear();
        emit changed();
    }
    api::EngineSettingsSet request;
    request.settings = next;
    if (!send_ || send_(request) == 0) {
        refuse(QStringLiteral("this engine has no settings path: nothing was sent"));
        return false;
    }
    return true;
}

void EngineSettingsControls::on_report(const api::EngineSettingsReport& r) {
    // The Report holds what the engine kept, so a refusal leaves the old value.
    eng_ = r.settings;
    reported_ = true;
    pending_ = r.pending;
    refusal_ = r.refusal == api::SettingsRefusal::None ? QString()
                                                       : QString::fromStdString(r.reason);
    emit changed();
}

void EngineSettingsControls::refuse(QString why) {
    refusal_ = std::move(why);
    emit changed();
}

QString EngineSettingsControls::autosave() const {
    return eng_.autosave_interval_s == 0 ? QStringLiteral("off")
                                         : QStringLiteral("%1 s").arg(eng_.autosave_interval_s);
}

QString EngineSettingsControls::autosaveKeep() const {
    return eng_.autosave_keep == 0 ? QStringLiteral("none") : QString::number(eng_.autosave_keep);
}

QString EngineSettingsControls::backups() const {
    return eng_.backup_count == 0 ? QStringLiteral("none") : QString::number(eng_.backup_count);
}

QString EngineSettingsControls::automatch() const {
    return QStringLiteral("%1 ms").arg(eng_.automatch_ms);
}

QString EngineSettingsControls::device() const {
    return eng_.device_id.empty() ? QString::fromLatin1(kSystemDefault)
                                  : QString::fromStdString(eng_.device_id);
}

QString EngineSettingsControls::buffer() const {
    return eng_.buffer_frames == 0 ? QStringLiteral("default")
                                   : QStringLiteral("%1 frames").arg(eng_.buffer_frames);
}

QString EngineSettingsControls::recordFolder() const {
    return eng_.record_folder.empty() ? QString::fromLatin1(kSessionsFolder)
                                      : QString::fromStdString(eng_.record_folder);
}

QString EngineSettingsControls::pendingText() const {
    QStringList parts;
    if (pending_ & api::kSettingsPendingSessionOpen) {
        parts << QStringLiteral("AutoMatch applies when a session is next opened");
    }
    if (pending_ & api::kSettingsPendingRestart) {
        parts << QStringLiteral("the device and buffer apply when the engine next starts");
    }
    if (pending_ & api::kSettingsPendingRecordFolder) {
        parts << QStringLiteral("the record folder is not in use: new sessions go to the "
                                "sessions folder (its drive was missing at start, or the "
                                "engine was started with --sessions); choose it again to use it");
    }
    return parts.join(QStringLiteral("; "));
}

}  // namespace sonora::ui
