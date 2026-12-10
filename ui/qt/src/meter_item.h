// SPDX-License-Identifier: GPL-3.0-or-later
//
// One channel's meter, drawn in the Qt Quick scene graph (ADR-0006: a custom
// QQuickItem, not a QWidget, not QPainter, not a stack of QML Rectangles).
//
// The item owns no timer and emits no signal when its level changes. The
// shell's single 60 Hz tick calls feed() and the item schedules a redraw;
// updatePaintNode() rewrites one fixed-size vertex buffer. Every meter uses
// the same vertex-colour material, so the batching renderer can draw all of
// them in one call.
#pragma once

#include <QPointer>
#include <QQuickItem>

#include "meter_model.h"
#include "shell_model.h"

class QSGNode;

namespace sonora::ui {

class MeterItem : public QQuickItem {
    Q_OBJECT
    // Set once by QML; neither is expected to change afterwards.
    Q_PROPERTY(int channel READ channel WRITE setChannel NOTIFY channelChanged)
    // 0 or 1 reads the monitor bus's left or right instead of a track.
    Q_PROPERTY(int busSide READ busSide WRITE setBusSide NOTIFY busSideChanged)
    // Post-fader: 0 or 1 reads that side of the track; -1 the louder side.
    Q_PROPERTY(int side READ side WRITE setSide NOTIFY sideChanged)
    // 0 or more reads that aux return's `side` instead of a track (ADR-0244).
    Q_PROPERTY(int auxBus READ auxBus WRITE setAuxBus NOTIFY auxBusChanged)
    // Level mode (plug-in meters): a dB value from telemetry instead of a
    // shell source, pushed through the same ballistics. `levelValid` false
    // draws "no data"; `levelDt` is the seconds each new value stands for.
    Q_PROPERTY(qreal levelDb READ levelDb WRITE setLevelDb NOTIFY levelDbChanged)
    Q_PROPERTY(bool levelValid READ levelValid WRITE setLevelValid NOTIFY levelValidChanged)
    Q_PROPERTY(qreal levelDt READ levelDt WRITE setLevelDt NOTIFY levelDtChanged)
    Q_PROPERTY(sonora::ui::ShellModel* source READ source WRITE setSource NOTIFY sourceChanged)

public:
    explicit MeterItem(QQuickItem* parent = nullptr);
    ~MeterItem() override;

    int channel() const { return channel_; }
    void setChannel(int c);
    int busSide() const { return bus_side_; }
    void setBusSide(int s);
    int side() const { return side_; }
    void setSide(int s);
    int auxBus() const { return aux_bus_; }
    void setAuxBus(int b);
    // The meter point changed: nothing shown before is worth falling from.
    void reset();
    ShellModel* source() const { return source_; }
    void setSource(ShellModel* s);

    qreal levelDb() const { return level_db_; }
    void setLevelDb(qreal db);
    bool levelValid() const { return level_valid_; }
    void setLevelValid(bool v);
    qreal levelDt() const { return level_dt_; }
    void setLevelDt(qreal dt);
    // One level sample with an explicit dt (tests drive the ballistics here).
    Q_INVOKABLE void feedDb(qreal db, qreal dt_s);

    // From the shell's tick, on the GUI thread.
    void feed(float peak, float dt_s);
    void setNoData();
    // Frames this meter asked for (tests count by events, not by waiting).
    uint64_t repaints() const { return repaints_; }
    // What the last requested frame shows (tests check it stays within half a pixel of the truth).
    const MeterBallistics& drawn() const { return drawn_; }
    const MeterBallistics& ballistics() const { return ballistics_; }

    Q_INVOKABLE void clearOver();

signals:
    void channelChanged();
    void busSideChanged();
    void sourceChanged();
    void sideChanged();
    void auxBusChanged();
    void levelDbChanged();
    void levelValidChanged();
    void levelDtChanged();

protected:
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;
    void componentComplete() override;
    void mousePressEvent(QMouseEvent* e) override;
    void geometryChange(const QRectF& now, const QRectF& before) override;

private:
    void attach();
    // Schedules a frame and records what that frame will show.
    void repaint();

    qreal level_db_ = -200.0;
    bool level_valid_ = false;
    qreal level_dt_ = 1.0 / 30.0;
    int channel_ = -1;
    int bus_side_ = -1;
    int side_ = -1;
    int aux_bus_ = -1;
    QPointer<ShellModel> source_;
    bool attached_ = false;
    MeterBallistics ballistics_;
    // What the last requested frame shows; feed() repaints only when the
    // ballistics have moved visibly from it (ADR-0365).
    MeterBallistics drawn_;
    bool drawn_valid_ = false;
    uint64_t repaints_ = 0;
};

}  // namespace sonora::ui
