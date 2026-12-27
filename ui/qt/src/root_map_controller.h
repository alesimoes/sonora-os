// SPDX-License-Identifier: GPL-3.0-or-later
//
// Qt face of AS Root's note map (ADR-0413): the window's `view` and `notes`,
// shaped as GuitarLayerLane.qml reads them, and `panelState`, which the plug-in's
// own panel shows so the way to the map is never hidden in a menu. The map, the
// lane and the listening are ui/root_notes; the finder runs on its own thread
// and is polled from a timer here.
//
// Apply replaces the automation lane of the insert's `note`: one undo step,
// "applied" only after the engine's Ok. A refusal is a held notice.
#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "insert_controller.h"
#include "sonora/ui_root_notes/root_finder.h"
#include "sonora/ui_root_notes/root_lane.h"
#include "sonora/ui_root_notes/root_map.h"
#include "sonora/ui_root_notes/root_take.h"

class QQuickItem;

namespace sonora::ui {

class RootMapController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap view READ view NOTIFY changed)
    Q_PROPERTY(QVariantList notes READ notes NOTIFY changed)

public:
    using FinderFactory = std::function<std::unique_ptr<ui_root_notes::RootFinder>()>;

    RootMapController(InsertController& inserts, std::function<std::string()> session_folder,
                      FinderFactory finder = ui_root_notes::make_root_finder, QObject* parent = nullptr);
    ~RootMapController() override;

    QVariantMap view() const { return view_; }
    QVariantList notes() const { return notes_; }

    // The map of the insert on display strip `strip`, slot `slot`. Edits not yet
    // applied are kept when the same insert is opened again.
    Q_INVOKABLE void open(int strip, int slot);
    // What the plug-in's panel says about its map: {shown, ready, text}.
    // `shown` is false for every other plug-in.
    Q_INVOKABLE QVariantMap panelState(int strip, int slot) const;

    Q_INVOKABLE void pickSource(int index);
    Q_INVOKABLE void analyze();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void apply();
    Q_INVOKABLE void dismissNotice();
    Q_INVOKABLE void select(int index, bool extend);
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void setSpan(int index, double start_s, double end_s);
    Q_INVOKABLE void addNote(double at_s, int semitone);
    // "mute", "delete", "up", "down", "octaveUp", "octaveDown", "selectAll",
    // "escape": true when it acted.
    Q_INVOKABLE bool key(const QString& name);

    void pollNow() { poll(); }   // tests: the timer's work now

signals:
    void changed();

private:
    ui_root_notes::RootSlot slot_of(int strip, int slot) const;
    void poll();
    void edited(bool did);
    void refresh();
    std::string status() const;
    std::string applied_text() const;

    InsertController& inserts_;
    std::function<std::string()> session_folder_;
    FinderFactory finder_factory_;
    std::unique_ptr<ui_root_notes::RootFinder> finder_;
    ui_root_notes::RootMap map_;
    model::Id track_ = 0, insert_ = 0;
    std::uint64_t generation_ = 0;
    std::string track_name_;
    std::vector<ui_root_notes::TakeTrack> sources_;
    int source_ = -1;
    std::string heard_;   // the track the notes came from; empty: from the lane
    std::string notice_;
    int percent_ = 0;
    bool dirty_ = false, applying_ = false;
    QTimer timer_;
    QVariantMap view_;
    QVariantList notes_;
    // The engine may answer an Apply after this window's controller is gone.
    std::shared_ptr<int> alive_ = std::make_shared<int>(0);
};

// Sets the window's `rootMap` property; the caller keeps the result alive.
std::unique_ptr<RootMapController> attach_root_map(QQuickItem* root, InsertController& inserts,
                                                   std::function<std::string()> session_folder);

}  // namespace sonora::ui
