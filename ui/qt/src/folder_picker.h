// SPDX-License-Identifier: GPL-3.0-or-later
//
// A folder chooser the appliance draws for itself (there is no desktop to
// borrow a dialog from), for Preferences' record folder (ADR-0204 amendment
// of 2026-11-15). It only browses: the folder chosen is sent to the engine,
// which checks it and refuses one it cannot use, so nothing here decides
// whether a folder is good. Reads folder listings on the GUI thread, which
// is what the import browser does too; a folder is a few dozen entries.
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

namespace sonora::ui {

class FolderPicker : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool shown READ shown NOTIFY changed)
    Q_PROPERTY(QString folder READ folder NOTIFY changed)
    Q_PROPERTY(QStringList folders READ folders NOTIFY changed)
    Q_PROPERTY(QVariantList places READ places NOTIFY changed)

public:
    // `places`: the roots offered beside the listing, each {name, path};
    // empty gives home and the removable-media roots that exist here.
    explicit FolderPicker(QObject* parent = nullptr, QVariantList places = {});

    // Shown at `start`, or the nearest folder above it that exists, or home:
    // a record folder on a drive that is gone opens where it was.
    Q_INVOKABLE void show(const QString& start);
    Q_INVOKABLE void hide();
    Q_INVOKABLE void go(const QString& path);
    Q_INVOKABLE void enter(const QString& name);
    Q_INVOKABLE void up();

    bool shown() const { return shown_; }
    const QString& folder() const { return folder_; }
    const QStringList& folders() const { return folders_; }
    const QVariantList& places() const { return places_; }

signals:
    void changed();

private:
    void list(const QString& path);

    bool shown_ = false;
    QString folder_;
    QStringList folders_;
    QVariantList places_;
};

}  // namespace sonora::ui
