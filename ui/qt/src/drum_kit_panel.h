// SPDX-License-Identifier: GPL-3.0-or-later
//
// The kit of the AS Drum Trigger insert the panel shows (ADR-0400): what the
// engine says its "kit" file slot holds, what that file is (name, layers,
// takes, read from its header), the kits kept on this machine, and loading
// one. As on the trim panel (TrimFiles) nothing is decided here: a kit is
// loaded when the engine answers that it is.
//
// Loading a kit from the interface also asks for Aligned timing (ADR-0400
// section 5); the insert model does that through `on_loaded`.
#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <cstdint>
#include <functional>
#include <string>

#include "sonora/drumkit/kit_library.h"
#include "trim_files.h"

namespace sonora::ui {

class DrumKitPanel : public QObject {
    Q_OBJECT
    // {offered, busy, path, name, error, kick: {layers, takes, composite},
    // snare: {...}}. `offered`: the engine answered with a kit slot. `name`
    // is empty with no kit; `error` is why the file held, or last chosen, is
    // not playing.
    Q_PROPERTY(QVariantMap view READ view NOTIFY changed)

public:
    explicit DrumKitPanel(QObject* parent = nullptr);

    // Not owned; null: no plugin files, nothing is offered.
    void setFiles(TrimFiles* files) { files_ = files; }
    void setFolders(drumkit::KitFolders folders) { folders_ = std::move(folders); }
    // Runs with the insert whose kit the engine just loaded on our request.
    void setOnLoaded(std::function<void(uint64_t)> fn) { on_loaded_ = std::move(fn); }

    // The panel turned to `insert` (0: none, or another plug-in). `stamp`
    // changes when the session's structure does (an undo may have put
    // another file in the slot): the engine is asked again.
    void show(uint64_t insert, const void* stamp);
    // A reply of the engine moved what is known.
    void replied();

    QVariantMap view() const { return view_; }
    // [{path, name, problem}], by name; read from the disk on every call.
    Q_INVOKABLE QVariantList kits() const;
    // An absolute path or a file: URL.
    Q_INVOKABLE void choose(const QString& path);

signals:
    void changed();

private:
    void publish();
    void describe(const std::string& path, QVariantMap& out);

    TrimFiles* files_ = nullptr;
    drumkit::KitFolders folders_;
    std::function<void(uint64_t)> on_loaded_;
    uint64_t insert_ = 0;
    uint64_t loading_ = 0;  // the insert a set of ours is waiting on
    const void* stamp_ = nullptr;
    // The last header read, so a redraw does not touch the disk.
    std::string read_path_;
    QVariantMap read_;
    QVariantMap view_;
};

}  // namespace sonora::ui
