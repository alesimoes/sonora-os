// SPDX-License-Identifier: GPL-3.0-or-later
#include "plugin_help_model.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

namespace sonora::ui {

namespace {

constexpr const char* kRoot = ":/sonora/plugin-help/";

// What a page must carry to be shown whole.
QString missing_section(const QVariantMap& m) {
    for (const char* key : {"title", "what"})
        if (m.value(QLatin1String(key)).toString().isEmpty()) return QLatin1String(key);
    for (const char* key : {"when", "how_to", "controls", "technical"})
        if (m.value(QLatin1String(key)).toList().isEmpty()) return QLatin1String(key);
    return QString();
}

}  // namespace

QString PluginHelpModel::resource(const QString& relative) { return QLatin1String(kRoot) + relative; }

QStringList PluginHelpModel::natives() {
    QStringList out;
    for (const QString& f : QDir(resource(QStringLiteral("help"))).entryList({QStringLiteral("*.json")}, QDir::Files))
        out.append(f.left(f.size() - 5));
    out.sort();
    return out;
}

QVariantMap PluginHelpModel::load(const QString& native, QString* error) {
    auto fail = [&](const QString& why) {
        if (error != nullptr) *error = why;
        return QVariantMap();
    };
    QFile file(resource(QStringLiteral("help/") + native + QStringLiteral(".json")));
    if (!file.open(QIODevice::ReadOnly)) return fail(QStringLiteral("no help for ") + native);
    QJsonParseError parse;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parse);
    if (doc.isNull() || !doc.isObject()) return fail(native + QStringLiteral(": ") + parse.errorString());
    const QVariantMap map = doc.object().toVariantMap();
    if (map.value(QStringLiteral("native")).toString() != native) return fail(native + QStringLiteral(": wrong native id"));
    const QString lacks = missing_section(map);
    if (!lacks.isEmpty()) return fail(native + QStringLiteral(": no ") + lacks);
    if (!QFile::exists(resource(map.value(QStringLiteral("circuit")).toString())))
        return fail(native + QStringLiteral(": circuit drawing missing"));
    if (error != nullptr) error->clear();
    return map;
}

void PluginHelpModel::setPlugin(const QString& native) {
    if (native == plugin_) return;
    plugin_ = native;
    content_.clear();
    circuit_url_.clear();
    error_.clear();
    if (!native.isEmpty()) {
        content_ = load(native, &error_);
        if (!content_.isEmpty()) circuit_url_ = QStringLiteral("qrc") + resource(content_.value(QStringLiteral("circuit")).toString());
    }
    emit changed();
}

}  // namespace sonora::ui
