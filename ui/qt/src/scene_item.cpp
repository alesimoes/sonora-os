// SPDX-License-Identifier: GPL-3.0-or-later
#include "scene_item.h"

#include <QFont>
#include <QFontMetricsF>
#include <QQuickWindow>
#include <QSGGeometryNode>
#include <QSGRendererInterface>
#include <QSGTextNode>
#include <QSGVertexColorMaterial>
#include <QTextLayout>
#include <map>

#include "render_counters.h"
#include "session_model.h"
#include "theme.h"
// ui/conductor/qt (ADR-0140): only in the Linux build, as in session_model_mix.cpp.
#if __has_include("conductor_ruler_edit.h")
#include "conductor_ruler_edit.h"
#include "conductor_ruler_qml.h"
#include "sonora/ui_conductor/conductor.h"
#define SONORA_UI_CONDUCTOR_EDIT 1
#endif

namespace sonora::ui {

namespace {

constexpr int kVerticesPerRect = 6;

// QSGVertexColorMaterial blends premultiplied colours.
void set_rect(QSGGeometry::ColoredPoint2D* v, const SceneRect& r) {
    const uint32_t a = r.argb >> 24;
    const auto pm = [a](uint32_t c) { return static_cast<uchar>((c & 0xffu) * a / 255u); };
    const uchar red = pm(r.argb >> 16), g = pm(r.argb >> 8), b = pm(r.argb);
    const auto al = static_cast<uchar>(a);
    const float x0 = r.x, y0 = r.y, x1 = r.x + r.w, y1 = r.y + r.h;
    v[0].set(x0, y0, red, g, b, al);
    v[1].set(x1, y0, red, g, b, al);
    v[2].set(x0, y1, red, g, b, al);
    v[3].set(x1, y0, red, g, b, al);
    v[4].set(x1, y1, red, g, b, al);
    v[5].set(x0, y1, red, g, b, al);
}

// Fills `node` with `rects`. The vertex buffer grows when it must and is
// reused otherwise; a rebuild is a copy, not an allocation.
QSGGeometryNode* rect_node(QSGGeometryNode* node, const SceneRect* rects, std::size_t count) {
    const int need = static_cast<int>(count) * kVerticesPerRect;
    if (node == nullptr) {
        node = new QSGGeometryNode;
        auto* g = new QSGGeometry(QSGGeometry::defaultAttributes_ColoredPoint2D(), need);
        g->setDrawingMode(QSGGeometry::DrawTriangles);
        node->setGeometry(g);
        node->setFlag(QSGNode::OwnsGeometry);
        node->setMaterial(new QSGVertexColorMaterial);
        node->setFlag(QSGNode::OwnsMaterial);
    } else if (node->geometry()->vertexCount() != need) {
        node->geometry()->allocate(need);
    }
    auto* v = node->geometry()->vertexDataAsColoredPoint2D();
    for (std::size_t i = 0; i < count; ++i) set_rect(v + i * kVerticesPerRect, rects[i]);
    node->markDirty(QSGNode::DirtyGeometry);
    return node;
}

// A geometry node with more than 65535 vertices is drawn only as far as that:
// the scene graph indexes a batch with 16 bits. A session of a dozen tracks
// passes it, and the tracks and lanes drawn last would be blank, so the
// rectangles are split over nodes of at most 10000 (60000 vertices).
constexpr std::size_t kRectsPerNode = 10000;

void rect_group(QSGNode* group, const std::vector<SceneRect>& rects) {
    render_counters().rects_uploaded.fetch_add(rects.size(), std::memory_order_relaxed);
    const std::size_t nodes =
        std::max<std::size_t>(1, (rects.size() + kRectsPerNode - 1) / kRectsPerNode);
    while (static_cast<std::size_t>(group->childCount()) < nodes) {
        group->appendChildNode(rect_node(nullptr, nullptr, 0));
    }
    while (static_cast<std::size_t>(group->childCount()) > nodes) {
        QSGNode* extra = group->lastChild();
        group->removeChildNode(extra);
        delete extra;
    }
    for (std::size_t i = 0; i < nodes; ++i) {
        const std::size_t first = i * kRectsPerNode;
        rect_node(static_cast<QSGGeometryNode*>(group->childAtIndex(static_cast<int>(i))),
                  rects.data() + first, std::min(kRectsPerNode, rects.size() - first));
    }
}

QFont label_font(int px) {
    QFont f;
    f.setFamilies({QString::fromLatin1(theme::kFontFamily), QString::fromLatin1(theme::kFontFallback)});
    f.setPixelSize(px);
    // Tabular figures, so a ruler's labels and a counter do not shimmer as
    // their digits change.
    f.setFeature(QFont::Tag("tnum"), 1);
    return f;
}

QColor colour(uint32_t argb) { return QColor::fromRgba(argb); }

// Replaces `parent`'s children with text nodes for `labels`, one per colour.
void label_nodes(QSGNode* parent, QQuickWindow* window, const std::vector<SceneLabel>& labels) {
    while (QSGNode* c = parent->firstChild()) {
        parent->removeChildNode(c);
        delete c;
    }
    if (window == nullptr || labels.empty()) return;
    std::map<std::pair<uint32_t, int>, QSGTextNode*> nodes;
    for (const SceneLabel& l : labels) {
        if (l.max_w < 8) continue;
        auto& node = nodes[{l.argb, l.px}];
        if (node == nullptr) {
            node = window->createTextNode();
            render_counters().text_nodes.fetch_add(1, std::memory_order_relaxed);
            node->setColor(colour(l.argb));
            node->setRenderType(QSGTextNode::QtRendering);
            parent->appendChildNode(node);
        }
        const QFont font = label_font(l.px);
        const QString text = QFontMetricsF(font).elidedText(QString::fromStdString(l.text),
                                                            Qt::ElideRight, l.max_w);
        if (text.isEmpty()) continue;
        QTextLayout layout(text, font);
        layout.beginLayout();
        layout.createLine();
        layout.endLayout();
        node->addTextLayout(QPointF(l.x, l.y), &layout);
    }
}

}  // namespace

SceneItem::SceneItem(QQuickItem* parent) : QQuickItem(parent) {
    setFlag(ItemHasContents, true);
    setClip(true);
}

SceneItem::~SceneItem() {
    if (session_) session_->detachItem(this);
}

void SceneItem::setSession(SessionModel* s) {
    if (s == session_) return;
    if (session_) session_->detachItem(this);
    session_ = s;
    if (session_) session_->attachItem(this);
    emit sessionChanged();
    if (isComponentComplete()) sizeChanged();
    markContentDirty();
}

void SceneItem::componentComplete() {
    QQuickItem::componentComplete();
    sizeChanged();
    markContentDirty();
}

void SceneItem::dirtyNow(unsigned mask) {
    if ((mask & waveDepends()) != 0) waves_dirty_ = true;
    if ((mask & contentDepends()) != 0) {
        content_dirty_ = true;
        overlay_dirty_ = true;
        drag_dirty_ = true;  // the lane left out of the content is drawn from the same state
    }
}

void SceneItem::markDirty(unsigned mask) {
    const bool was = content_dirty_ || waves_dirty_;
    dirtyNow(mask);
    if (!was && !content_dirty_ && !waves_dirty_) return;
    polish();
    update();
}

void SceneItem::markDragLaneDirty() {
    drag_dirty_ = true;
    polish();
    update();
}

void SceneItem::markOverlayDirty() {
    overlay_dirty_ = true;
    polish();
    update();
}

void SceneItem::geometryChange(const QRectF& now, const QRectF& before) {
    QQuickItem::geometryChange(now, before);
    if (now.size() != before.size()) {
        sizeChanged();
        markContentDirty();
    }
}

void SceneItem::updatePolish() {
    if (session_ == nullptr) return;
    beforePolish();
    RenderCounters& counters = render_counters();
    counters.polishes.fetch_add(1, std::memory_order_relaxed);
    // A waveform rebuild draws the decor over it again too: the decor is
    // the cheap part, and the two are built in one pass.
    if (content_dirty_ || waves_dirty_) {
        counters.content_rebuilds.fetch_add(1, std::memory_order_relaxed);
        ++counters.by_class[metaObject()->className()].content;
        const bool waves = waves_dirty_ || waveDepends() == 0;
        if (waves && waveDepends() != 0) counters.wave_rebuilds.fetch_add(1, std::memory_order_relaxed);
        buildContent(content_, waves);
        counters.wave_columns.fetch_add(content_.stats.wave_columns, std::memory_order_relaxed);
        counters.peak_calls.fetch_add(content_.stats.peak_calls, std::memory_order_relaxed);
        content_dirty_ = false;
        content_uploaded_ = false;
        if (waves) {
            waves_dirty_ = false;
            waves_uploaded_ = false;
        }
    }
    if (drag_dirty_) {
        counters.drag_lane_rebuilds.fetch_add(1, std::memory_order_relaxed);
        buildDragLane(drag_lane_);
        drag_dirty_ = false;
        drag_uploaded_ = false;
    }
    if (overlay_dirty_) {
        counters.overlay_rebuilds.fetch_add(1, std::memory_order_relaxed);
        ++counters.by_class[metaObject()->className()].overlay;
        buildOverlay(overlay_);
        overlay_dirty_ = false;
        overlay_uploaded_ = false;
    }
}

QSGNode* SceneItem::updatePaintNode(QSGNode* old, UpdatePaintNodeData*) {
    render_counters().paint_updates.fetch_add(1, std::memory_order_relaxed);
    // As MeterItem: the software adaptation cannot draw vertex-coloured
    // geometry, and the shell's banner says so in red.
    if (window() && window()->rendererInterface()->graphicsApi() == QSGRendererInterface::Software) {
        delete old;
        return nullptr;
    }
    QSGNode* root = old;
    if (root == nullptr) {
        root = new QSGNode;
        root->appendChildNode(new QSGNode);  // content: under the waveforms
        root->appendChildNode(new QSGNode);  // waves
        root->appendChildNode(new QSGNode);  // top: over the waveforms
        root->appendChildNode(new QSGNode);  // labels
        // The drag layer, between the content and the overlay: its rectangles, then its labels.
        QSGNode* drag = new QSGNode;
        drag->appendChildNode(new QSGNode);
        drag->appendChildNode(new QSGNode);
        root->appendChildNode(drag);
        root->appendChildNode(new QSGNode);  // overlay
        content_uploaded_ = overlay_uploaded_ = drag_uploaded_ = waves_uploaded_ = false;
        shown_labels_.clear();
        shown_drag_labels_.clear();
        labels_shown_ = drag_labels_shown_ = false;
    }
    QSGNode* content = root->childAtIndex(0);
    QSGNode* waves = root->childAtIndex(1);
    QSGNode* top = root->childAtIndex(2);
    QSGNode* labels = root->childAtIndex(3);
    QSGNode* drag = root->childAtIndex(4);
    QSGNode* overlay = root->childAtIndex(5);
    if (!waves_uploaded_) {
        rect_group(waves, content_.waves);
        waves_uploaded_ = true;
    }
    if (!content_uploaded_) {
        rect_group(content, content_.rects);
        rect_group(top, content_.top);
        upload_labels(labels, content_.labels, shown_labels_, labels_shown_);
        content_uploaded_ = true;
    }
    if (!drag_uploaded_) {
        rect_group(drag->childAtIndex(0), drag_lane_.rects);
        upload_labels(drag->childAtIndex(1), drag_lane_.labels, shown_drag_labels_,
                      drag_labels_shown_);
        drag_uploaded_ = true;
    }
    if (!overlay_uploaded_) {
        rect_group(overlay, overlay_);
        overlay_uploaded_ = true;
    }
    return root;
}

void SceneItem::upload_labels(QSGNode* parent, const std::vector<SceneLabel>& labels,
                              std::vector<SceneLabel>& shown, bool& valid) {
    if (valid && labels == shown) return;
    label_nodes(parent, window(), labels);
    // Without a window no node was made, so the next upload must try again.
    valid = window() != nullptr;
    shown = labels;
}

// --- timeline ---

void TimelineItem::buildContent(Scene& out, bool waves) {
    session_->buildTimeline(out, waves, dpr_);
}

double TimelineItem::deviceRatio() const {
    return window() != nullptr ? window()->effectiveDevicePixelRatio() : 1.0;
}

void TimelineItem::beforePolish() {
    const double dpr = deviceRatio();
    if (dpr == dpr_) return;
    dpr_ = dpr;
    dirtyNow(kDirtyView);
}

void TimelineItem::itemChange(ItemChange change, const ItemChangeData& data) {
    SceneItem::itemChange(change, data);
    // Another screen, or the window moved to one of another scale: the
    // columns follow the device pixels (beforePolish reads the ratio).
    if (change == ItemDevicePixelRatioHasChanged || change == ItemSceneChange) markDirty(kDirtyView);
}

void TimelineItem::buildOverlay(std::vector<SceneRect>& out) { session_->buildOverlay(out); }

void TimelineItem::buildDragLane(Scene& out) { session_->buildDragLane(out); }

void TimelineItem::geometryChange(const QRectF& now, const QRectF& before) {
    resizing_ = true;
    SceneItem::geometryChange(now, before);
    resizing_ = false;
}

void TimelineItem::sizeChanged() {
    if (!session_ || !isComponentComplete()) return;
    if (resizing_) session_->viewportResized(width(), height());
    else session_->setViewport(width(), height());
}

// --- ruler ---

void RulerItem::setFormat(int f) {
    if (f == format_) return;
    format_ = f;
    emit formatChanged();
    markContentDirty();
}

void RulerItem::buildContent(Scene& out, bool) {
    session_->buildRuler(static_cast<TimeFormat>(format_), height(), out);
}

void MarkerRulerItem::buildContent(Scene& out, bool) { session_->buildMarkerRuler(height(), out); }

void ConductorRulerItem::setKind(int k) {
    if (k == kind_) return;
    kind_ = k;
    emit kindChanged();
    markContentDirty();
}

void ConductorRulerItem::buildContent(Scene& out, bool) {
    session_->buildConductorRuler(kind_ == 2   ? ConductorRuler::Track
                                  : kind_ == 1 ? ConductorRuler::Meter
                                               : ConductorRuler::Tempo,
                                  height(), out);
}

// --- conductor ruler editing (ADR-0140): the reads; the logic is ui/conductor's ---

#ifdef SONORA_UI_CONDUCTOR_EDIT
QString ConductorRulerItem::editorQml() const { return QString::fromUtf8(conductor_ruler_qml()); }

int ConductorRulerItem::markAt(qreal x) const {
    return session_ && kind_ == 0 ? conductor_edit::mark_at(session_->controller(), x) : -1;
}

qreal ConductorRulerItem::markX(int mark) const {
    if (!session_) return 0;
    const EditController& ctl = session_->controller();
    const auto& map = ctl.snapshot().settings.tempo;
    // -1, or a mark that is gone: the insertion point, where a new change goes.
    const bool mark_ok = mark >= 0 && static_cast<std::size_t>(mark) < map.size();
    return ctl.view().x_of(mark_ok ? map[static_cast<std::size_t>(mark)].at
                                   : ctl.selection().insertion);
}

QString ConductorRulerItem::dragLabel(int mark, qreal dy, bool wholeBpm) const {
    if (!session_) return QString();
    return QString::fromStdString(
        conductor_edit::drag_label(session_->controller(), mark, dy, wholeBpm));
}

QString ConductorRulerItem::tempoText(int mark) const {
    if (!session_) return QString();
    return QString::fromStdString(conductor_edit::tempo_text(session_->controller(), mark));
}

QString ConductorRulerItem::meterText(qreal x) const {
    if (!session_) return QString();
    return QString::fromStdString(conductor_edit::meter_text(session_->controller(), x));
}

namespace {
QVariantList numbers(const std::vector<std::uint32_t>& v) {
    QVariantList out;
    for (std::uint32_t n : v) out.append(static_cast<int>(n));
    return out;
}
}  // namespace

QVariantList ConductorRulerItem::meterBeats() const { return numbers(conductor::meter_choices().beats); }

QVariantList ConductorRulerItem::meterNotes() const { return numbers(conductor::meter_choices().notes); }
#else
QString ConductorRulerItem::editorQml() const { return QString(); }
int ConductorRulerItem::markAt(qreal) const { return -1; }
qreal ConductorRulerItem::markX(int) const { return 0; }
QString ConductorRulerItem::dragLabel(int, qreal, bool) const { return QString(); }
QString ConductorRulerItem::tempoText(int) const { return QString(); }
QString ConductorRulerItem::meterText(qreal) const { return QString(); }
QVariantList ConductorRulerItem::meterBeats() const { return {}; }
QVariantList ConductorRulerItem::meterNotes() const { return {}; }
#endif

}  // namespace sonora::ui
