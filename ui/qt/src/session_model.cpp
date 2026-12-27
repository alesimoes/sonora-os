// SPDX-License-Identifier: GPL-3.0-or-later
#include "session_model.h"

#include "file_portal.h"
#include "fine_wave_cache.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QSettings>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTimer>
#include <QVariantMap>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

#include "fader_taper.h"
#include "scene_item.h"
#include "timeline_scene_autolane.h"
#include "edit_clipboard.h"
#include "session_files.h"
#include "paste_bring_in.h"
#include "sonora/api/consolidate_argument.h"
#include "sonora/api/messages.h"
#include "sonora/api/render.h"
#include "sonora/command.h"
#include "sonora/model/render_in_place.h"
#include "sonora/model/session_file.h"
#include "sonora/model/session_template.h"
#include "transport_model.h"
#include "session_model_support.h"
#include "warp_controller.h"

namespace sonora::ui {

using namespace model;

namespace {

// The counters move with the playhead; re-publishing their text every
// fourth tick (15 Hz) is the shell's state rate and faster than anyone
// reads a counter.
constexpr unsigned kCounterEvery = 4;

bool same(const Selection& a, const Selection& b) {
    return a.track == b.track && a.tracks == b.tracks && a.region == b.region &&
           a.insertion == b.insertion &&
           a.start == b.start && a.end == b.end && a.picked == b.picked && a.lead == b.lead &&
           a.chosen == b.chosen && a.objects == b.objects;
}

bool same(const LaneScale& a, const LaneScale& b) {
    return a.param == b.param && a.span == b.span && a.centre == b.centre &&
           a.fit_half == b.fit_half;
}

bool same_scales(const ViewState& a, const ViewState& b) {
    if (a.lane_scales.size() != b.lane_scales.size()) return false;
    auto j = b.lane_scales.begin();
    for (const auto& [key, s] : a.lane_scales) {
        if (key != j->first || !same(s, j->second)) return false;
        ++j;
    }
    return true;
}

bool same(const ViewState& a, const ViewState& b) {
    return same_scales(a, b) && a.fpp == b.fpp && a.scroll == b.scroll && a.scroll_y == b.scroll_y &&
           a.width == b.width && a.height == b.height && a.track_height == b.track_height &&
           a.wave_scale == b.wave_scale && a.open == b.open && a.tops == b.tops &&
           a.lanes == b.lanes && a.comp_lane_height == b.comp_lane_height &&
           a.gain_lines == b.gain_lines;
}

bool same(const Drag& a, const Drag& b) {
    // A Pencil stroke grows with every move while the rest stays put: its
    // preview is redrawn as it grows (ADR-0096).
    return a.kind == b.kind && a.moved == b.moved && a.start == b.start && a.end == b.end &&
           a.region == b.region && a.track_end == b.track_end && a.lane == b.lane &&
           a.row_to == b.row_to && a.copy == b.copy && a.pencil.size() == b.pencil.size() &&
           a.gain_db == b.gain_db && a.caught == b.caught &&
           a.loops == b.loops;   // the Loop trim moves nothing else
}

}  // namespace

SessionModel::SessionModel(TimelineDocument& doc, const PeakSource& peaks, bool synthetic_peaks,
                           QObject* parent)
    : QObject(parent),
      doc_(doc),
      peaks_(peaks),
      synthetic_peaks_(synthetic_peaks),
      sessions_dir_(default_sessions_dir()),
      templates_dir_(default_templates_dir()),
      saved_revision_(doc.revision()),
      ctl_(doc) {
    ctl_.set_marker_views(&marker_views_, {});
    ctl_.set_gain_lines(true);
    // A block landing redraws the waveforms, on this thread.
    fine_waves_ = std::make_shared<FineWaveCache>([this] {
        QMetaObject::invokeMethod(this, [this] { peaksReady(); }, Qt::QueuedConnection);
    });
    // The engine's autosave file is the "saved HH:MM" source; polled slowly,
    // it costs one stat every few seconds.
    stamp_ = new AutosaveStamp([this] { return file_; },
                               [](const QString& file) -> uint64_t {
                                   const QFileInfo info(autosave_file_of(file));
                                   return info.exists() ? static_cast<uint64_t>(info.lastModified().toMSecsSinceEpoch())
                                                        : 0;
                               },
                               5000, this);
    // ADR-0303: the engine says when a Load opened its autosave.
    doc_.on_restored = [this](uint64_t at_ms) { noteRestored(at_ms); };
    connect(this, &SessionModel::sessionOpened, this, &SessionModel::dismissInputOffer);
    // Paste across sessions (ADR-0142): the clipboard remembers where its audio came from.
    const auto folder = [this] { return engine_folder_.toStdString(); };
    ctl_.set_session_folder_source(folder);
    ctl_.set_bring_in(make_paste_bring_in(folder));
    updateCounters(true);
    // The list is a view over this session's work; the next one starts
    // without it.
    connect(this, &SessionModel::sessionOpened, this, [this]() { setWindowConfigsOpen(false); });
}


QObject* SessionModel::importer() {
    if (import_ == nullptr) {
        ImportModel::Hooks h;
        h.session_folder = [this] { return engine_folder_; };
        h.sessions_dir = [this] { return sessions_dir_; };
        h.recording = [this] { return overlay_.recording; };
        import_ = new ImportModel(ctl_, std::move(h), this);
        connect(import_, &ImportModel::heldNotice, this, &SessionModel::heldNotice);
        connect(import_, &ImportModel::imported, this, [this](int) { sync(); });
    }
    return import_;
}

QObject* SessionModel::warp() {
    if (warp_ == nullptr) warp_ = new WarpController(ctl_, peaks_, this);
    return warp_;
}

QObject* SessionModel::sessionImporter() {
    if (session_import_ == nullptr) {
        session_planner_ = std::make_unique<DiskImportPlanner>(ctl_);
        session_copier_ = std::make_unique<DiskImportCopier>();
        session_applier_ = std::make_unique<ControllerImportApplier>(
            ctl_, [this] { return overlay_.recording; },
            [this] { return engine_folder_.toStdString(); });
        session_import_ = new SessionImportModel(*session_planner_, *session_copier_,
                                                 *session_applier_, this);
        connect(session_import_, &SessionImportModel::imported, this, [this](int) { sync(); });
    }
    return session_import_;
}

QObject* SessionModel::foreignImporter() {
    if (foreign_import_ == nullptr) {
        foreign_converter_ = std::make_unique<InterchangeConverter>();
        ForeignImportModel::Hooks h;
        h.sessions_dir = [this] { return sessions_dir_; };
        h.recording = [this] { return overlay_.recording; };
        h.remembered_folder = [] { return QSettings(QStringLiteral("Sonora"), QStringLiteral("sonora-ui")).value(QStringLiteral("import/lastFolder")).toString(); };
        h.remember_folder = [](const QString& dir) { QSettings(QStringLiteral("Sonora"), QStringLiteral("sonora-ui")).setValue(QStringLiteral("import/lastFolder"), dir); };
        h.native_dialog = [this] { return system_file_dialog_available(!native_file_dialog_allowed_); };
        h.open_session = [this](const QString& file, bool discard, std::string& why) {
            return openSessionFile(file, discard, why);
        };
        foreign_import_ = new ForeignImportModel(*foreign_converter_, std::move(h), this);
        // The window shows the new session: the same refresh an Open gets.
        connect(foreign_import_, &ForeignImportModel::imported, this, [this](const QString&) { sync(); });
    }
    return foreign_import_;
}

bool SessionModel::requestSessionImport() {
    if (overlay_.recording) {
        emit heldNotice(QStringLiteral("Stop recording before Import Session Data."));
        return false;
    }
    emit importSessionRequested();
    return true;
}

void SessionModel::attachItem(SceneItem* item) {
    if (std::find(items_.begin(), items_.end(), item) == items_.end()) items_.push_back(item);
}

void SessionModel::detachItem(SceneItem* item) {
    items_.erase(std::remove(items_.begin(), items_.end(), item), items_.end());
}

void SessionModel::sync() {
    // Held: the operator is watching the region that moved, not the status
    // line, and the lane it left behind no longer matches what plays there.
    const std::string left_behind = ctl_.take_follow_notice();
    if (!left_behind.empty()) emit heldNotice(q(left_behind));
    const Snapshot& s = ctl_.snapshot();
    // What changed, as DirtyBits: each item rebuilds the layers drawn from
    // it (ADR-0377 §2).
    unsigned content = 0;
    if (s.revision != seen_revision_) {
        seen_revision_ = s.revision;
        content |= kDirtyDocument;
        emit contentChanged();
        emit hscrollChanged();
        emit mixChanged();
        emit markersChanged();
        emit eventListChanged();
        emit rowsChanged();
        if (dirty() != seen_dirty_) {
            seen_dirty_ = dirty();
            emit sessionChanged();
        }
    }
    const int m = static_cast<int>(ctl_.mode()),
              t = static_cast<int>(ctl_.tool()) + 16 * static_cast<int>(ctl_.trim_mode()) +
                  256 * static_cast<int>(ctl_.grab_mode()),
              g = static_cast<int>(ctl_.grid()) + (ctl_.snap() ? 256 : 0);
    const int fades = static_cast<int>(ctl_.fade_shape()) * 16 +
                      static_cast<int>(ctl_.crossfade_shape());
    const uint64_t clip = ctl_.clipboard_serial();
    const int follows = (ctl_.automation_follows_edit() ? 1 : 0) | (ctl_.quick_swipe() ? 2 : 0);
    if (m != seen_mode_ || t != seen_tool_ || g != seen_grid_ || fades != seen_fades_ ||
        clip != seen_clip_ || follows != seen_follows_) {
        seen_clip_ = clip;
        seen_follows_ = follows;
        if (m != seen_mode_ || g != seen_grid_) content |= kDirtyEdit;  // grid lines follow them
        seen_mode_ = m;
        seen_tool_ = t;
        seen_grid_ = g;
        seen_fades_ = fades;
        emit editStateChanged();
    }
    bool overlay = false;
    if (!seen_sel_valid_ || !same(seen_sel_, ctl_.selection())) {
        seen_sel_ = ctl_.selection();
        seen_sel_valid_ = true;
        content |= kDirtySelection;
        overlay = true;
        emit selectionChanged();
        emit eventListChanged();
        updateCounters(true);
    }
    if (ctl_.event_lane() != seen_event_lane_) {
        seen_event_lane_ = ctl_.event_lane();
        emit eventListChanged();
    }
    if (!seen_view_valid_ || !same(seen_view_, ctl_.view())) {
        seen_view_ = ctl_.view();
        seen_view_valid_ = true;
        content |= kDirtyView;
        overlay = true;
        emit viewChanged();
        emit hscrollChanged();
        emit rowsChanged();
    }
    {
        const auto lane = ctl_.lane_selection();
        if (lane.lane != seen_lane_.lane || lane.track != seen_lane_.track ||
            lane.start != seen_lane_.start || lane.end != seen_lane_.end) {
            seen_lane_ = lane;
            content |= kDirtyLane;
            emit selectionChanged();
        }
    }
    bool drag_layer = false;
    {
        // A pointer move inside one lane drag redraws that lane alone; the press
        // that starts it and the release that ends it rebuild the content once.
        const Drag& now = ctl_.drag();
        const DragLayerStep step = drag_layer_step(seen_drag_, now, same(seen_drag_, now));
        if (step != DragLayerStep::None) {
            drag_layer = step == DragLayerStep::Lane;
            // Until the pointer moves, a gesture changes no waveform (a drag
            // draws its region elsewhere only once moved): a click is decor.
            if (step == DragLayerStep::Content) {
                content |= seen_drag_.moved || now.moved ? kDirtyDrag : kDirtyGesture;
            }
            seen_drag_ = now;
        }
    }
    for (SceneItem* item : items_) {
        if (drag_layer && content == 0) item->markDragLaneDirty();
        if (content != 0) item->markDirty(content);
        if (overlay) item->markOverlayDirty();
    }
    syncGuides();
}


bool SessionModel::run(bool ok, const std::string& why) {
    sync();
    if (!ok && !why.empty()) emit refused(q(why));
    return ok;
}

void SessionModel::documentUpdated() {
    const model::Snapshot& s = ctl_.snapshot();
    if (ctl_.selection().track >= static_cast<int>(s.edit->tracks.size())) {
        ctl_.document_replaced();
    } else if (ctl_.selection().region != kNoId &&
               find_region(s, ctl_.selection().region) == nullptr) {
        ctl_.clear_selection();
    }
    ctl_.clamp_selection();
    // Another interface's edit can arrive at the revision an edit of ours
    // was shown at, so the revision alone does not say the content changed.
    seen_revision_ = UINT64_MAX;
    // A stopped take's region has arrived (or the document moved on without
    // it): what the engine placed is drawn now, not the live overview.
    if (!live_.recording() && !live_.empty()) {
        live_.clear();
        for (SceneItem* item : items_) item->markOverlayDirty();
    }
    sync();
    saveAfterOpen();
    followRateSwitch();
}

void SessionModel::onTransport(const TransportSnapshot& t, bool alive) {
    // A stale read is a seqlock miss, not a stop (ADR-0007 §3): keep what is
    // shown, as TransportModel does, or the bar counter drops to the
    // insertion point while the Transport window keeps the playhead.
    if (alive && t.stale) return;
    noteEngineToggles(t, alive);
    if (alive) half_speed_.on_transport(t.state);
    const bool rolling = alive && t.state != TransportMode::Stopped;
    const bool recording = rolling && t.state == TransportMode::Recording;
    const auto playhead = static_cast<Frames>(t.playhead_frames);
    const bool changed = rolling != overlay_.rolling || recording != overlay_.recording ||
                         (rolling && playhead != overlay_.playhead);
    ctl_.note_transport(rolling, playhead);
    overlay_.rolling = rolling;
    overlay_.recording = recording;
    if (rolling) overlay_.playhead = playhead;
    if (!changed) return;
    if (rolling && ctl_.follow(playhead)) sync();
    for (SceneItem* item : items_) item->markOverlayDirty();
    updateCounters(++transport_ticks_ % kCounterEvery == 0 || !rolling);
    emit transportMoved();
}

void SessionModel::onLiveTake(const EngineFrame& f, const std::vector<float>& peaks, bool alive) {
    const bool drawn = !live_.empty();
    if (!alive) {
        // The engine that comes back says what it kept; a take drawn
        // growing for an engine that is gone would be one nobody records.
        live_.clear();
    } else {
        if (f.transport.stale) return;
        // A count-off records nothing yet.
        const bool recording =
            f.transport.state == TransportMode::Recording && !f.transport.counting_off;
        const auto& tracks = ctl_.snapshot().edit->tracks;
        live_armed_.assign(f.tracks.size(), false);
        live_audio_.assign(tracks.size(), false);
        for (std::size_t i = 0; i < f.tracks.size(); ++i) live_armed_[i] = f.tracks[i].armed;
        for (std::size_t i = 0; i < tracks.size(); ++i) {
            live_audio_[i] = tracks[i]->kind == model::TrackKind::Audio;
        }
        live_.tick(recording, static_cast<Frames>(f.transport.playhead_frames), live_armed_,
                   live_audio_, peaks, ctl_.snapshot().settings.transport);
    }
    if (!drawn && live_.empty()) return;
    for (SceneItem* item : items_) item->markOverlayDirty();
}

void SessionModel::updateCounters(bool force) {
    if (!force) return;
    const Frames at = overlay_.rolling ? overlay_.playhead : ctl_.selection().insertion;
    const QString main = q(format_time(main_fmt_, at, ctl_.snapshot().settings));
    const QString sub = q(format_time(sub_fmt_, at, ctl_.snapshot().settings));
    if (main == main_counter_ && sub == sub_counter_) return;
    main_counter_ = main;
    sub_counter_ = sub;
    emit counterChanged();
}

}  // namespace sonora::ui
