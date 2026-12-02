// SPDX-License-Identifier: GPL-3.0-or-later
//
// The help of a native plug-in, as the "?" on its panel shows it: one JSON per
// processor (docs/plugins/help/<native>.json) and its circuit drawing
// (docs/plugins/circuits/<native>.svg), both compiled into the interface as
// resources, so the help is on the stick and never a download. The same JSON
// feeds the public site (https://sonoraos.web.app, copied from docs/plugins/help by its generator).
//
// A file that does not parse, or lacks a section, is refused with its reason
// (error()) and the panel shows no "?": a help page that is half there would
// be a control that lies.
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace sonora::ui {

class PluginHelpModel : public QObject {
    Q_OBJECT
    // The processor's directory under plugins/native ("opto", "as2a", "eq"...).
    Q_PROPERTY(QString plugin READ plugin WRITE setPlugin NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    // {title, tagline, what, when[], how_to[], controls[{key, label, range,
    //  default, what, tips}], technical[{topic, text}], circuit_caption, ...}
    Q_PROPERTY(QVariantMap content READ content NOTIFY changed)
    Q_PROPERTY(QString circuitUrl READ circuitUrl NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)

public:
    explicit PluginHelpModel(QObject* parent = nullptr) : QObject(parent) {}

    QString plugin() const { return plugin_; }
    void setPlugin(const QString& native);
    bool available() const { return error_.isEmpty() && !content_.isEmpty(); }
    QVariantMap content() const { return content_; }
    QString circuitUrl() const { return circuit_url_; }
    QString error() const { return error_; }

    // Every processor that has a help file in the resources, sorted.
    static QStringList natives();
    // The parsed file, or an empty map with `error` set.
    static QVariantMap load(const QString& native, QString* error);
    // The resource path of a file under the help root ("help/opto.json").
    static QString resource(const QString& relative);

signals:
    void changed();

private:
    QString plugin_;
    QVariantMap content_;
    QString circuit_url_;
    QString error_;
};

}  // namespace sonora::ui
