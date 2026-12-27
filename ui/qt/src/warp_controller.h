// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Warp panel's side of the session (clip.warp): the selected clip, the
// markers placed on it, and the moves proposed to follow another track's
// take or the grid. It only prepares the tempo.edit words; the panel sends
// them, and nothing here changes the session.
#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <string>
#include <vector>

#include "edit_controller.h"
#include "peak_source.h"
#include "sonora/ui_elastic/timing_proposals.h"
#include "sonora/ui_elastic/warp_markers.h"
#include "sonora/ui_elastic/warp_panel.h"

namespace sonora::ui {

class WarpController : public QObject {
    Q_OBJECT
    // The panel itself (warp_panel.h), for its host to create.
    Q_PROPERTY(QString panelQml READ panelQml CONSTANT)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QString unavailableReason READ unavailableReason NOTIFY changed)
    Q_PROPERTY(QString regionName READ regionName NOTIFY changed)
    Q_PROPERTY(QString regionLength READ regionLength NOTIFY changed)
    Q_PROPERTY(QVariantList markers READ markers NOTIFY changed)
    Q_PROPERTY(QString warpList READ warpList NOTIFY changed)
    // The tracks with audio under the clip, then the grid values.
    Q_PROPERTY(QStringList references READ references NOTIFY changed)
    // [{at, offset, accepted, doubled}], one line per proposed move.
    Q_PROPERTY(QVariantList proposals READ proposals NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)

public:
    WarpController(EditController& ctl, const PeakSource& peaks, QObject* parent = nullptr)
        : QObject(parent), ctl_(ctl), peaks_(peaks) {}

    // On the selected clip. False with the reason when there is no single
    // audio clip to warp; an engine without the stretcher still opens it, to
    // say so where it stays on screen.
    bool open(std::string& why);

    QString panelQml() const { return QString::fromUtf8(warp_panel_qml()); }
    bool available() const { return unavailable_.isEmpty(); }
    QString unavailableReason() const { return unavailable_; }
    QString regionName() const { return name_; }
    QString regionLength() const;
    QVariantList markers() const;
    QString warpList() const { return list_of(markers_.markers()); }
    QStringList references() const { return references_; }
    QVariantList proposals() const;
    QString summary() const { return summary_; }

    // Each answers "" or why it did nothing.
    Q_INVOKABLE QString addMarkerAtCursor();
    Q_INVOKABLE QString moveMarker(int index, double ms);
    Q_INVOKABLE QString removeMarker(int index);
    Q_INVOKABLE QString findHits(const QString& reference, double toleranceMs, int strength);
    Q_INVOKABLE void setAccepted(int index, bool accepted);
    // {words, problem}: the accepted moves as "SRC:DST,...", or why not.
    Q_INVOKABLE QVariantMap followList() const;
    // The words were sent: the markers and moves were frames of the old audio.
    Q_INVOKABLE void sent();

signals:
    void changed();

private:
    static QString list_of(const std::vector<api::WarpMarker>& markers);
    // The clip, still as it was when the panel opened; null with why.
    const model::Region* clip(std::string& why) const;
    void list_references(const model::Region& r);
    bool track_hits(const QString& name, const model::Region& r, std::vector<std::int64_t>& out,
                    std::string& why) const;
    void grid_hits(int grid, const model::Region& r, std::vector<std::int64_t>& out) const;
    std::uint32_t rate() const;

    EditController& ctl_;
    const PeakSource& peaks_;
    QString unavailable_;
    QString name_;
    model::Region opened_;
    WarpMarkers markers_;
    QStringList references_;
    std::vector<model::Id> reference_tracks_;
    TimingProposals proposals_;
    QString summary_;
};

}  // namespace sonora::ui
