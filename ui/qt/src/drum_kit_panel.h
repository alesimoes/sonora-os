// SPDX-License-Identifier: GPL-3.0-or-later
//
// The kit of the AS Drum Trigger insert the panel shows (ADR-0400): what the
// engine says its "kit" file slot holds, what that file is (name, layers,
// takes, read from its header), the kits kept on this machine, and loading
// one. As on the trim panel (TrimFiles) nothing is decided here: a kit is
// loaded when the engine answers that it is.
#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <cstdint>
#include <string>

#include "sonora/drumkit/kit_library.h"
#include "trim_files.h"

namespace sonora::ui {

class DrumKitPanel : public QObject {
    Q_OBJECT
    // {offered, busy, path, name, error, drums: [{layers, takes, composite}]},
    // one per choice of the plugin's `drum`. `offered`: the engine answered with a kit slot. `name`
    // is empty with no kit; `error` is why the file held, or last chosen, is
    // not playing.
    Q_PROPERTY(QVariantMap view READ view NOTIFY changed)

public:
    explicit DrumKitPanel(QObject* parent = nullptr);

    // Not owned; null: no plugin files, nothing is offered.
    void setFiles(TrimFiles* files) { files_ = files; }
    void setFolders(drumkit::KitFolders folders) { folders_ = std::move(folders); }

    // The panel turned to `insert` (0: none, or another plug-in). `stamp`
    // changes when the session's structure does (an undo may have put
    // another file in the slot): the engine is asked again.
    void show(uint64_t insert, const void* stamp);
    // A reply of the engine moved what is known.
    void replied() {
        read_path_.clear();  // a set may have replaced the file under the same path
        publish();
    }

    QVariantMap view() const { return view_; }
    // [{path, name, problem}], by name; read from the disk on every call.
    Q_INVOKABLE QVariantList kits(int drum = -1) const;
    // An absolute path or a file: URL.
    Q_INVOKABLE void choose(const QString& path);

signals:
    void changed();

private:
    void publish();
    void describe(const std::string& path, QVariantMap& out);

    TrimFiles* files_ = nullptr;
    drumkit::KitFolders folders_;
    uint64_t insert_ = 0;
    const void* stamp_ = nullptr;
    // The last header read, so a redraw does not touch the disk.
    std::string read_path_;
    QVariantMap read_;
    QVariantMap view_;
};

}  // namespace sonora::ui
