// SPDX-License-Identifier: GPL-3.0-or-later
//
// The scene-graph items of the Edit window: the timeline and its rulers.
// Custom QQuickItems drawing in the Qt Quick scene graph (ADR-0006): one
// vertex-coloured geometry node for all of a layer's rectangles, and text
// nodes for its labels -- not QWidgets, not QPainter, not QML Rectangles.
//
// The work is split by thread the way Qt Quick intends. What to draw is
// computed on the GUI thread in updatePolish(), from timeline_scene.h, and
// only when something changed (an edit, a zoom, a scroll, a resize). The
// render thread's updatePaintNode() copies the result into vertices. The
// overlay (playhead, insertion cursor) is a separate node so the 60 Hz
// playhead moves without rebuilding a single waveform column.
#pragma once

#include <QPointer>
#include <QQuickItem>
#include <QString>
#include <QVariantList>
#include <vector>

#include "session_model.h"
#include "timeline_scene.h"

class QSGNode;

namespace sonora::ui {


class SceneItem : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(sonora::ui::SessionModel* session READ session WRITE setSession NOTIFY sessionChanged)

public:
    explicit SceneItem(QQuickItem* parent = nullptr);
    ~SceneItem() override;

    SessionModel* session() const { return session_; }
    void setSession(SessionModel* s);

    // From SessionModel, on the GUI thread. Neither emits a signal.
    void markContentDirty();
    void markOverlayDirty();
    // Only the drag layer: the lane being edited, drawn apart from the content
    // so a pointer move does not rebuild the timeline (ADR-0364 §5).
    void markDragLaneDirty();

    // What the last polish produced. For tests, which check pixels against
    // it, and for nothing else.
    const Scene& content() const { return content_; }
    const std::vector<SceneRect>& overlay() const { return overlay_; }
    const Scene& dragLane() const { return drag_lane_; }

signals:
    void sessionChanged();

protected:
    virtual void buildContent(Scene& out) = 0;
    virtual void buildOverlay(std::vector<SceneRect>& out) { out.clear(); }
    virtual void buildDragLane(Scene& out) { out.clear(); }
    virtual void sizeChanged() {}

    void updatePolish() override;
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;
    void geometryChange(const QRectF& now, const QRectF& before) override;
    void componentComplete() override;

    QPointer<SessionModel> session_;

private:
    Scene content_;
    std::vector<SceneRect> overlay_;
    Scene drag_lane_;
    bool content_dirty_ = true;
    bool overlay_dirty_ = true;
    bool drag_dirty_ = true;
    bool content_uploaded_ = false;
    bool overlay_uploaded_ = false;
    bool drag_uploaded_ = false;
};

// The track lanes: regions, waveforms, grid, selection, playhead.
class TimelineItem : public SceneItem {
    Q_OBJECT
public:
    using SceneItem::SceneItem;

protected:
    void buildContent(Scene& out) override;
    void buildOverlay(std::vector<SceneRect>& out) override;
    void buildDragLane(Scene& out) override;
    void sizeChanged() override;
    void geometryChange(const QRectF& now, const QRectF& before) override;

private:
    // True while a layout is resizing the item: the session then takes the
    // new size at once and tells QML of it one turn of the event loop later
    // (SessionModel::viewportResized), because what QML does with the news
    // (the scroll bar, the sample bar) moves the very layout that is
    // resizing the item, which it reports as a binding loop on its height.
    bool resizing_ = false;
};

// One ruler: timecode, bars|beats or min:secs.
class RulerItem : public SceneItem {
    Q_OBJECT
    // 0 timecode, 1 bars|beats, 2 min:secs (TimeFormat's order).
    Q_PROPERTY(int format READ format WRITE setFormat NOTIFY formatChanged)
public:
    using SceneItem::SceneItem;
    int format() const { return format_; }
    void setFormat(int f);

signals:
    void formatChanged();

protected:
    void buildContent(Scene& out) override;

private:
    int format_ = 0;
};

// The Tempo or the Meter ruler, from the session's tempo map.
class ConductorRulerItem : public SceneItem {
    Q_OBJECT
    // 0 tempo, 1 meter, 2 tempo track (ConductorRuler's order).
    Q_PROPERTY(int kind READ kind WRITE setKind NOTIFY kindChanged)
    // ConductorRulerEdit.qml's text (ui/conductor/qt, ADR-0140): EditWindow
    // creates it over the ruler; "" where that module is not built.
    Q_PROPERTY(QString editorQml READ editorQml CONSTANT)
public:
    using SceneItem::SceneItem;
    int kind() const { return kind_; }
    void setKind(int k);
    QString editorQml() const;

    // What the editor reads while it edits; SessionModel's conductor* calls
    // make the changes. `x` is in this item's pixels, `mark` a map index.
    Q_INVOKABLE int markAt(qreal x) const;  // -1 on a miss
    Q_INVOKABLE qreal markX(int mark) const;
    Q_INVOKABLE QString dragLabel(int mark, qreal dy, bool wholeBpm) const;
    Q_INVOKABLE QString tempoText(int mark) const;  // -1: at the insertion point
    Q_INVOKABLE QString meterText(qreal x) const;
    Q_INVOKABLE QVariantList meterBeats() const;
    Q_INVOKABLE QVariantList meterNotes() const;

signals:
    void kindChanged();

protected:
    void buildContent(Scene& out) override;

private:
    int kind_ = 0;
};

// The Markers ruler: the session's markers and selection markers.
class MarkerRulerItem : public SceneItem {
    Q_OBJECT
public:
    using SceneItem::SceneItem;

protected:
    void buildContent(Scene& out) override;
};

}  // namespace sonora::ui
