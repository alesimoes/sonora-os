// SPDX-License-Identifier: GPL-3.0-or-later
//
// Show/Hide Tracks and track heights (ADR-0106): the Tracks list window and
// the four interface commands (track.height, track.hide, track.show_all,
// window.tracks_list). Answers the Edit view's row geometry as its RowPolicy.
//
// Interface state, kept per machine by the store and keyed by session id, so
// a session opened later starts from its own views and never from the last
// one's. An armed track is never hidden: its meter and its record state are
// the only sign to the operator that a take will happen, and a row that is
// not on screen cannot show them. The refusal is held until dismissed.
#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "sonora/command.h"
#include "track_row_geometry.h"
#include "track_views.h"

namespace sonora::ui {

// What the model reads of the session and the engine, injected so a test
// needs neither.
struct TrackViewSource {
    std::function<std::string()> session_id;
    std::function<int()> count;
    std::function<std::uint64_t(int)> track_id;
    std::function<std::string(int)> name;
    std::function<bool(int)> armed;
    // The tracks selected, ascending; left empty a command acts on its target.
    std::function<std::vector<int>()> selected;
    // The height of a plain row and of the track area, in pixels; left
    // empty, a drag and "fit" are refused (a test without a view).
    std::function<double()> base_height;
    std::function<double()> view_height;
    // Scrolls the track area so that row is at its top; left empty, "fit"
    // sizes the rows and leaves the view where it was.
    std::function<void(int)> reveal;
};

class TrackViewModel : public QObject, public RowPolicy {
    Q_OBJECT
    Q_PROPERTY(bool open READ open WRITE setOpen NOTIFY openChanged)
    // One entry per track, in display order: {index, name, height, hidden, armed}.
    Q_PROPERTY(QVariantList rows READ rows NOTIFY changed)
    Q_PROPERTY(int hiddenCount READ hiddenCount NOTIFY changed)
    // The last refusal, held until dismissed or the session changes.
    Q_PROPERTY(QString notice READ notice NOTIFY noticeChanged)
    // Which extra bands the Edit track header shows from Large height, as
    // bits: 1 I/O, 2 Inserts, 4 Sends, 8 Fader. Per session, I/O on at first.
    Q_PROPERTY(int headerViews READ headerViews NOTIFY headerViewsChanged)

public:
    TrackViewModel(TrackViewStore& store, TrackViewSource source, QObject* parent = nullptr);

    void installCommands(CommandRegistry& local);

    // RowPolicy.
    bool active() const override;
    RowSpec row(int index, std::uint64_t track) const override;

    bool open() const { return open_; }
    void setOpen(bool on);
    QVariantList rows() const;
    int hiddenCount() const;
    QString notice() const;

    // False, with the reason in `why`, when nothing changed. `preset` is one
    // of the six names, or "up" / "down" (one preset from where the row is).
    bool setHeight(int index, const std::string& preset, std::string& why);
    // track_view_heights.cpp. The same for several rows; "fit" shares the
    // track area between them. True when at least one row changed.
    bool setHeights(const std::vector<int>& rows, const std::string& preset, std::string& why);
    // A height of the row's own, in pixels, clamped between mini and extreme.
    bool setHeightPx(int index, double px, std::string& why);
    bool hide(int index, std::string& why);
    // Hides every track of `rows` that is not armed. An armed one stays and
    // `why` names them; true when at least one was hidden.
    bool hideTracks(const std::vector<int>& rows, std::string& why);
    bool show(int index);
    bool showAll(std::string& why);
    // Shows `keep` and hides every other track (Pro Tools' Show Only). Tracks
    // only: buses and aux keep their state. An armed track stays visible;
    // `armed_kept` names them so the operator is told, not left guessing.
    bool showOnly(const std::vector<int>& keep, std::string& armed_kept);

    // The session or the arming may have changed under the views (another one
    // opened, tracks moved, added, removed or armed): emits changed() when
    // rows() reads differently.
    void sync();

    // For the window: the same, with a refusal held in `notice`.
    Q_INVOKABLE bool setHeightHeld(int index, const QString& preset);
    // Every track at once (Ctrl-click on a height), and the selected ones.
    Q_INVOKABLE bool setAllHeightsHeld(const QString& preset);
    Q_INVOKABLE bool setSelectedHeightsHeld(int index, const QString& preset);
    // The drag of a row's lower edge: silent, the edge simply stops at the limits.
    Q_INVOKABLE void dragHeight(int index, qreal px);
    // "mini" to "extreme": the preset the row's height is nearest to.
    Q_INVOKABLE QString heightOf(int index) const;
    Q_INVOKABLE bool setHiddenHeld(int index, bool hidden);
    Q_INVOKABLE bool showAllHeld();
    Q_INVOKABLE bool showOnlyHeld(const QList<int>& keep);
    Q_INVOKABLE void dismissNotice();
    // False for a name other than io, inserts, sends or fader: refused, not guessed.
    Q_INVOKABLE bool toggleHeaderView(const QString& name);
    int headerViews() const;

signals:
    void openChanged();
    void changed();
    void headerViewsChanged();
    void noticeChanged();
    // A refusal the operator must see: the shell shows it until dismissed.
    void heldNotice(const QString& text);

private:
    // Drops what belonged to the session that was open before.
    void checkSession() const;
    bool valid(int index, std::string& why) const;
    bool armed(int index) const;
    TrackView view(int index) const;
    void hold(const std::string& why);
    void touched();
    void write(int index, const TrackView& v);

    TrackViewStore& store_;
    TrackViewSource src_;
    bool open_ = false;
    mutable QString notice_;
    mutable int header_views_ = 1;
    mutable std::string seen_session_;
    // What changed() last announced: rows() is bound in QML, which reads it
    // again only when told.
    std::string announced_session_;
    QVariantList announced_rows_;
    // active() runs on every row layout; the scan behind it is redone only
    // when the session, the track count or a view changed.
    mutable std::string cache_session_;
    mutable int cache_count_ = -1;
    mutable std::uint64_t generation_ = 0, cache_generation_ = ~std::uint64_t{0};
    mutable bool cache_active_ = false;
};

}  // namespace sonora::ui
