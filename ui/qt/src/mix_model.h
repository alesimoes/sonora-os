// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix window's console gestures on the monitor bus, for QML: fader
// rides, typed values, and the Pro Tools modifier clicks on solo and mute.
// The values themselves are SessionModel's (the document's); this is what
// a hand on a strip does to them.
//
// A fader ride (PT-RG, "Mix Window"): while the fader moves, the engine
// hears it through a ParameterChange per step, a track's gain atomic, and
// the document is not touched; on release one SetMix saves where it stopped
// (messages.h: "the end of the gesture is saved with the model's SetMix").
// So a ride is one document change, not one per pixel, and the cap follows
// the hand without waiting for the engine's echo. The cap shows the ride's
// value until then (rideTrack/rideGain).
//
// The live path is used only where it is true: a track the engine has
// (ParameterChange addresses engine track i, which plays the document's
// display track i, engine_control_server.h). The monitor bus has no
// ParamId, and a track past the engine's count has no atomic, so those
// ride as before: a SetMix (or SetMonitorBus) per step, which the engine
// applies as it goes. Never a cap that moves while the sound does not.
//
// An interrupted ride must not leave the engine and the document apart, so:
//
//   - A ride holds its track, not its strip. If that track moves or leaves,
//     or the document becomes another session (an Open, a reconnection),
//     before release, the ride is dropped with the reason on the status
//     line and saves nothing; the steps a release would have saved onto
//     whatever now sits under the hand are never written.
//   - A ride dropped after its steps reached the engine puts that one
//     engine track back to the document. The engine covers the rest since
//     PR #71: it applies the document's mix on a Resync and on any change
//     of the mix, the track order or the session, and when a client leaves
//     (a lost link, an interface that crashed) it puts back the tracks that
//     client was the last to ride. What it cannot see is a step sent before
//     this interface saw another interface's reorder or Open: the step
//     arrives after the engine applied that mix and lands on whichever
//     track is now at its index, and the engine has nothing to say it is
//     stale. Only the dropped ride's index is sent: sending every gain on
//     each new document (PR #61) overrode another interface's ride, which
//     the engine deliberately leaves alone when a client attaches, and made
//     this interface that track's last rider.
//
// The trim fader (ADR-0027 §8 slice 5). In Trim (Pro Tools' Touch/Trim)
// and Write/Trim the volume fader is the trim fader, as in Pro Tools' Trim
// modes: a ride sends ParamId::VolumeTrim with Touch, Move and Release, the
// engine's Track::trim() atomic, and never Gain, and nothing is saved at
// release. The trim is session state, not a mix field: the engine sets it
// to 0 dB at a Load, so this interface keeps what it last sent to each
// track and forgets it when a session opens. What the strip shows (trims,
// trimLanes) is what plays: the ride while held; in Write/Trim the trim
// fader, which plays until it moves again; in Touch/Trim, released, the
// trim lane at the playhead (trimLanes says a lane plays) or 0 dB. A track
// the engine does not have has no trim atomic: its trim ride is refused,
// since there is no SetMix to fall back on.
//
// Groups (ADR-0041). A ride on a member whose group links Volume moves the
// other members too: each gets a ParameterChange per step, relative to
// where it was when the hand landed (or all to one value, in an Absolute
// group), and its own Touch and Release. The release is still one SetMix of
// the ridden track, which the controller expands to a Compound of the
// group's members, so the document is changed once for the whole group. A
// trim ride is never linked.
//
// Modifier clicks, as the Pro Tools Reference Guide documents them for
// Windows:
//   Alt-click solo or mute    every track to the clicked track's new state
//   Ctrl-click solo           solo safe on or off (TrackMix::solo_safe), a
//                             SetMix like any other mix field; the track's
//                             own solo is left as it was. Control is checked
//                             before Alt, so Ctrl+Alt is solo safe, never a
//                             solo of every track
// A plain click is the track.toggle_solo / track.toggle_mute command, the
// same path as the key, so QML sends it through ShellModel::invoke.
#pragma once

#include <QObject>
#include <QTimer>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "group_modifier.h"
#include "sonora/api/messages.h"
#include "sonora/model/groups.h"
#include "sonora/model/model.h"

namespace sonora::ui {

class SessionModel;

class MixModel : public QObject {
    Q_OBJECT
    // The strip whose fader is being ridden: a track, -1 for the monitor
    // bus, kNoRide (-2) for none. Its cap and readout show rideGain.
    Q_PROPERTY(int rideTrack READ rideTrack NOTIFY rideChanged)
    // rideGain is the trim's dB in a trim ride (rideTrim).
    // Per step, apart from rideChanged (begin and end): only the ridden
    // strip reads it, so a step does not wake every strip's bindings.
    Q_PROPERTY(qreal rideGain READ rideGain NOTIFY rideGainChanged)
    Q_PROPERTY(bool rideTrim READ rideTrim NOTIFY rideChanged)
    // Per track: the trim the strip shows in a trim mode (dB, 0 elsewhere),
    // and whether that is the trim lane playing rather than the trim fader.
    Q_PROPERTY(QList<qreal> trims READ trims NOTIFY trimsChanged)
    Q_PROPERTY(QList<bool> trimLanes READ trimLanes NOTIFY trimsChanged)
    // Per track: the volume lane plays under the fader (Read, Touch or Latch
    // with points, or a Latch ride still sounding), and the dB it plays now.
    // The cap and readout show that, not the static (mix_lane_faders.cpp).
    Q_PROPERTY(QList<bool> faderLanes READ faderLanes NOTIFY faderLanesChanged)
    Q_PROPERTY(QList<qreal> faderLaneGains READ faderLaneGains NOTIFY faderLanesChanged)
    // What the strips' meters read, said on the strips themselves; and the
    // line above the strips.
    // "pre" (the input) or "post" (after the fader, the default): one choice
    // for every strip, and the caption follows it.
    Q_PROPERTY(QString meterPoint READ meterPoint WRITE setMeterPoint NOTIFY meterPointChanged)
    Q_PROPERTY(QString trackMeterCaption READ trackMeterCaption NOTIFY meterPointChanged)
    Q_PROPERTY(QString busMeterCaption READ busMeterCaption CONSTANT)
    Q_PROPERTY(QString note READ note NOTIFY meterPointChanged)
    // The Mix window's views (ui-design.md, "Mixer strip anatomy"): which
    // sections of a strip are shown. Interface state, outside the session
    // file (session-format.md, ADR-0007 5); it goes back to the defaults
    // when another session opens. Inserts F-J are hidden by default; the
    // sends' F-J is SendModel::bank.
    // The groups, for the strips' tags and the group buttons. trackGroups is
    // per track: an index into the lists below, -1 for none.
    Q_PROPERTY(QList<int> trackGroups READ trackGroups NOTIFY groupsChanged)
    Q_PROPERTY(QStringList groupNames READ groupNames NOTIFY groupsChanged)
    Q_PROPERTY(QList<bool> groupSuspended READ groupSuspended NOTIFY groupsChanged)
    // "Relative" or "Absolute", then what it links: "Volume, Mute, Solo, Arm".
    Q_PROPERTY(QStringList groupSummaries READ groupSummaries NOTIFY groupsChanged)
    Q_PROPERTY(bool showIO READ showIO WRITE setShowIO NOTIFY viewsChanged)
    Q_PROPERTY(bool showInsertsAE READ showInsertsAE WRITE setShowInsertsAE NOTIFY viewsChanged)
    Q_PROPERTY(bool showInsertsFJ READ showInsertsFJ WRITE setShowInsertsFJ NOTIFY viewsChanged)
    Q_PROPERTY(bool showSends READ showSends WRITE setShowSends NOTIFY viewsChanged)
    // VCA masters and folders (ADR-0048). vcas: one map each, {name, gainDb,
    // gainText, mute, count}. trackVcas: per track, the names of the VCAs it
    // is on, joined, "" for none. trackFolders: per track, the index in
    // folders or -1. folders: {name, count, open, mute, solo}. A folder
    // closed in the window (interface state, back to open when a session
    // opens) shows as one card at its first track's place and its other
    // tracks have no slot: trackSlots gives each track's place among the
    // slotCount, -1 for a hidden one; folderCards: {slot, folder, name,
    // count, mute, solo} for each closed folder.
    Q_PROPERTY(QVariantList vcas READ vcas NOTIFY structureChanged)
    Q_PROPERTY(QStringList trackVcas READ trackVcas NOTIFY structureChanged)
    Q_PROPERTY(QList<int> trackFolders READ trackFolders NOTIFY structureChanged)
    Q_PROPERTY(QVariantList folders READ folders NOTIFY structureChanged)
    Q_PROPERTY(QList<int> trackSlots READ trackSlots NOTIFY structureChanged)
    Q_PROPERTY(int slotCount READ slotCount NOTIFY structureChanged)
    Q_PROPERTY(QVariantList folderCards READ folderCards NOTIFY structureChanged)

public:
    static constexpr int kNoRide = -2;

    // Sends a ParameterChange for an engine track: gain (linear 0..4) or pan
    // (-1..1), with the hand's gesture. A ride sends Touch when the hand
    // lands, Move per step and Release when it lets go, so the engine's
    // Touch, Latch and Write modes know when the operator holds the control
    // (ADR-0027 section 3). Empty: there is no live path, and every step is
    // a SetMix.
    using GainSender = std::function<void(uint32_t track, api::ParamId param, float value,
                                          api::Gesture gesture)>;
    // The engine's track count, as its latest Hello says: asked when used,
    // so a restarted engine with another count is followed (PR #67 review).
    using EngineTracks = std::function<uint32_t()>;

    // `audible`: the engine plays the monitor bus (the real engine, ADR-0009);
    // false on the built-in fake engine, which plays nothing.
    MixModel(SessionModel& session, GainSender sender, EngineTracks engine_tracks, bool audible,
             QObject* parent = nullptr);

    // The AutoMatch default: how long the cap takes from a released Touch ride
    // to the static (ADR-0131). The user's own time is a later Preferences item.
    static constexpr int kGlideMs = 250;
    using NsClock = std::function<uint64_t()>;
    // For tests: the clock the glide is read against, in ns.
    void setGlideClock(NsClock c) { now_ns_ = std::move(c); }
    // The cap's dB for `track` now: mid-glide between the released ride and
    // the static, the static otherwise. QML re-reads it as its animation ticks.
    Q_INVOKABLE qreal glideGain(int track) const;
    Q_INVOKABLE bool gliding(int track) const;
    int rideTrack() const { return ride_track_; }
    qreal rideGain() const { return ride_db_; }
    bool rideTrim() const { return ride_track_ != kNoRide && ride_trim_; }
    QList<qreal> trims() const;
    QList<bool> trimLanes() const;
    QList<bool> faderLanes() const { return fader_lanes_; }
    QList<qreal> faderLaneGains() const { return fader_lane_gains_; }
    // A value set by hand (typed, Alt-click, a Read drag) on a fader whose
    // lane plays would not be heard: true, and the reason and way out said.
    Q_INVOKABLE bool refuseFaderEdit(int track);
    QString trackMeterCaption() const;
    QString meterPoint() const;
    // Anything but "pre" or "post" is ignored: a point nobody can name
    // would draw a meter that reads nothing in particular.
    void setMeterPoint(const QString& point);
    QString busMeterCaption() const;
    QString note() const;
    bool showIO() const { return show_io_; }
    bool showInsertsAE() const { return show_inserts_ae_; }
    bool showInsertsFJ() const { return show_inserts_fj_; }
    bool showSends() const { return show_sends_; }
    void setShowIO(bool on) { setView(show_io_, on); }
    void setShowInsertsAE(bool on) { setView(show_inserts_ae_, on); }
    void setShowInsertsFJ(bool on) { setView(show_inserts_fj_, on); }
    void setShowSends(bool on) { setView(show_sends_, on); }
    QVariantList vcas() const;
    QStringList trackVcas() const;
    QList<int> trackFolders() const;
    QVariantList folders() const;
    QList<int> trackSlots() const;
    int slotCount() const;
    QVariantList folderCards() const;

    // --- VCA masters (ADR-0048) ---
    // Both take the selected tracks. A refusal is a held notice.
    Q_INVOKABLE bool newVca(const QString& name);
    Q_INVOKABLE bool assignVca(int vca);
    Q_INVOKABLE bool removeVca(int vca);
    // One step of the VCA fader's drag; each is a SetVcaMix, which the
    // engine applies as it goes (a VCA has no live parameter of its own).
    Q_INVOKABLE void vcaDrag(int vca, qreal dy, qreal travel, bool fine);
    Q_INVOKABLE void resetVca(int vca);
    Q_INVOKABLE bool setVcaGainText(int vca, const QString& text);
    Q_INVOKABLE bool toggleVcaMute(int vca);
    // --- folders ---
    Q_INVOKABLE bool newFolder(const QString& name);
    Q_INVOKABLE bool dissolveFolder(int folder);
    Q_INVOKABLE void toggleFolderOpen(int folder);
    Q_INVOKABLE bool toggleFolderMute(int folder);
    Q_INVOKABLE bool toggleFolderSolo(int folder);

    // ParameterChanges sent by rides, for the tests.
    uint64_t liveSteps() const { return live_steps_; }

    QList<int> trackGroups() const;
    QStringList groupNames() const;
    QList<bool> groupSuspended() const;
    QStringList groupSummaries() const;
    // --- groups: each one operation, one undo step (EditController) ---
    // The selected tracks become a group named `name` ("Group N" if empty).
    Q_INVOKABLE bool groupSelected(const QString& name);
    Q_INVOKABLE bool dissolveGroup(int track);
    Q_INVOKABLE bool suspendGroup(int track);
    Q_INVOKABLE bool setGroupRelative(int track, bool relative);
    // `attribute`: "volume", "mute", "solo" or "arm".
    Q_INVOKABLE bool toggleGroupAttribute(int track, const QString& attribute);

    // --- a fader ride: press, moves, release ---
    // `modifiers`: Ctrl+Shift latches the hold to this track alone, from the
    // press to the release, whatever the keys do in between (same for a pan).
    Q_INVOKABLE void beginRide(int track, int modifiers = 0);
    // `dy` pixels down on a fader with `travel` pixels; `fine` is Ctrl.
    Q_INVOKABLE void ride(int track, qreal dy, qreal travel, bool fine);
    Q_INVOKABLE void endRide(int track);
    // Alt-click on a fader in a trim mode: the trim to 0 dB, as one touch
    // and release, leaving the volume as it is.
    Q_INVOKABLE void resetTrim(int track);
    // The track is in Trim or Write/Trim: its fader is the trim fader.
    Q_INVOKABLE bool trimMode(int track) const;

    // The wheel: a burst of notches over one control is one hold, released
    // kWheelHoldMs after the last notch, so it commits one SetMix.
    static constexpr int kWheelHoldMs = 250;
    Q_INVOKABLE void wheelPan(int track, qreal dx, qreal width, bool fine, int modifiers = 0);
    Q_INVOKABLE void wheelRide(int track, qreal dy, qreal travel, bool fine, int modifiers = 0);
    // Ends a wheel hold whose last notch is kWheelHoldMs old by the clock
    // (the timer calls this; tests move the clock and call it).
    void wheelTick();
    // Escape: puts a held pan or fader back to its press value, sends its
    // Release and commits nothing. False when nothing was held.
    bool cancelHold();

    // --- typed values: the readouts are fields (Return sets, Escape leaves) ---
    // False, with the reason on the status line, for text that is not one.
    Q_INVOKABLE bool setGainText(int track, const QString& text);
    Q_INVOKABLE bool setPanText(int track, const QString& text);
    // Ctrl-drag is a tenth of the motion, as on the fader. The hand landing
    // and lifting are the pan's touch and release (see a fader ride).
    Q_INVOKABLE void beginPan(int track, int modifiers = 0);
    Q_INVOKABLE void endPan(int track);
    Q_INVOKABLE void panDrag(int track, qreal dx, qreal width, bool fine, int modifiers = 0);

    // --- the strip's automation mode selector (ADR-0027) ---
    // One SetMix: "Off", "Read", "Touch", "Latch", "Write", "Trim" or
    // "Write/Trim", as SessionModel::automationModes names them.
    Q_INVOKABLE bool setAutomationMode(int track, const QString& mode);

    // --- solo and mute clicks with a modifier (Qt::KeyboardModifiers) ---
    // True when the modifier was this one's to handle; false for a plain
    // click, which QML sends as the command.
    Q_INVOKABLE bool soloClick(int track, int modifiers);
    Q_INVOKABLE bool muteClick(int track, int modifiers);

signals:
    void rideChanged();
    void rideGainChanged();
    // A pan is held (or let go) on `track`, `value` is what its strip shows.
    // Carries the value so no strip re-reads the whole pan list per move.
    void panHeld(int track, bool held, qreal value);
    void groupsChanged();
    void viewsChanged();
    void meterPointChanged();
    void trimsChanged();
    void faderLanesChanged();
    void structureChanged();

private:
    void setView(bool& field, bool on) {
        if (field == on) return;
        field = on;
        emit viewsChanged();
    }
    void resetViews();
    // The first member of folder `folder` in display order, -1 for none.
    int folderFirst(int folder) const;
    bool folderOpen(int folder) const;
    // A refusal the operator must see: held, not the status line.
    bool vcaResult(bool ok, const std::string& why);
    // The other members of `track`'s Volume group, set up as a ride begins.
    void beginPeers(int track);
    void movePeers(float db);
    // Each peer's Release: at its last ridden value, or (`to_document`) at
    // what the document holds, for a ride that was dropped.
    void releasePeers(bool to_document);
    void sessionOpened();
    bool live(int track) const;
    // Where a trim ride on `track` starts, so nothing jumps: the trim fader
    // in Write/Trim, the trim lane at the playhead (or 0 dB) in Touch/Trim.
    float trimNow(int track, bool& lane) const;
    float trimNow(int track, const QString& mode, bool& lane) const;
    float heldTrim(model::Id track) const;
    // The dB the volume lane (or a Latch ride) plays on `track` in `mode`;
    // false where the static is what plays.
    bool playedGain(int track, const QString& mode, float& db) const;
    // A drag in Read has nothing to move.
    bool readOwnsFader(int track) const;
    // A Latch ride released at `db` while rolling plays on until the stop.
    void latch(int track, float db);
    // A ride over a lane that moved with nothing writing it: not saved, said.
    void sayNotWritten(int track);
    void refreshFaderLanes();
    // A live ride on `track` now is a Touch pass's: its lane holds it and the
    // engine returns to the static at the release.
    bool writes(int track) const;
    void sendLive(int track, float db, api::Gesture gesture = api::Gesture::Move);
    // Every track's solo (or mute) to `on`, one SetMix per track that differs.
    void setAll(bool solo, bool on);
    // The document changed: a ride whose track or session is not there any
    // more is dropped.
    void documentChanged();
    // False, with the ride dropped and the reason said, when the ride's
    // track is no longer the strip it began on or its session was replaced.
    bool rideStillHolds();
    // A dropped hold always ends with a Release to the engine index it
    // touched, so that index is never left touched (Latch and Write would
    // keep writing the held value into whatever track takes the index).
    // The Release carries the value the document holds for the track now
    // at that index; past the document's tracks it carries the hold's own
    // last value, so what the engine plays does not jump. dropRide sends
    // only when the ride touched or stepped the engine.
    void dropRide(const std::string& why);
    // The same for a pan hold: false, with a Release to the touched index.
    bool panStillHolds();
    void dropPan(const std::string& why);
    // Ends the wheel hold, if any, with the release a mouse lift would.
    void endWheel();
    void cancelRide();
    // True when a wheel notch on `track` of `kind` may start or extend its hold.
    bool wheelClaim(int track, int kind, int modifiers);

    SessionModel& session_;
    GainSender sender_;
    EngineTracks engine_tracks_;
    bool audible_;
    GroupScope ride_scope_ = GroupScope::Linked;   // latched at the press
    GroupScope pan_scope_ = GroupScope::Linked;
    int ride_track_ = kNoRide;
    model::Id ride_id_ = 0;       // the ridden track; 0 for the bus
    uint64_t ride_generation_ = 0;
    float ride_db_ = 0.0f;
    float ride_from_db_ = 0.0f;
    bool ride_sent_live_ = false;
    bool ride_touched_ = false;   // a Touch went out and wants its Release
    // Some of the ride played in Touch while rolling: the
    // pass's lane holds it, so the static is not set (ADR-0027 §8).
    bool ride_wrote_ = false;
    int glide_track_ = kNoRide;
    float glide_from_db_ = 0.0f;
    uint64_t glide_start_ns_ = 0;
    NsClock now_ns_;
    uint64_t nowNs() const;
    bool ride_trim_ = false;      // the ride is the trim fader's (VolumeTrim)
    struct RidePeer {
        int index;
        model::Id id;
        float from_db;
        float last_db;
        bool touched;
        model::VolumeMode mode;   // resolved once per ride (ADR-0287 rule 2)
    };
    std::vector<RidePeer> ride_peers_;
    // What each track's engine trim atomic holds, as this interface last
    // sent it; a track not here is at 0 dB. Cleared when a session opens.
    std::map<model::Id, float> held_trim_db_;
    std::map<model::Id, float> latched_db_;
    // The ride began at the lane's value, not the static's. Such a value is
    // never saved: a group follows by the difference from the static, so the
    // peers would jump by however far the lane is from it.
    bool ride_over_lane_ = false;
    QList<bool> fader_lanes_;
    QList<qreal> fader_lane_gains_;
    int pan_track_ = kNoRide;     // the engine track whose pan the hand holds
    model::Id pan_id_ = 0;
    uint64_t pan_generation_ = 0;
    float pan_value_ = 0.0f;      // the held pan's last value sent
    float pan_from_ = 0.0f;       // the pan when the hand landed
    bool pan_wrote_ = false;      // a move was made where a lane writes it
    int pan_cancelled_ = kNoRide; // Escape took this track's hold; the press goes on
    // The wheel's hold: which control, and when the last notch came.
    int wheel_kind_ = 0;          // 0 none, 1 pan, 2 fader
    int wheel_track_ = kNoRide;
    uint64_t wheel_last_ns_ = 0;
    QTimer wheel_timer_;
    uint64_t live_steps_ = 0;
    bool meter_post_ = true;
    bool show_io_ = true;
    bool show_inserts_ae_ = true;
    bool show_inserts_fj_ = false;
    bool show_sends_ = true;
    // Folders shown closed; the interface's, cleared when a session opens.
    std::set<model::Id> closed_folders_;
};

}  // namespace sonora::ui
