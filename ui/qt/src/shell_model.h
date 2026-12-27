// SPDX-License-Identifier: GPL-3.0-or-later
//
// The shell's view of the engine, and its one clock.
//
// ShellModel owns the single 60 Hz GUI-thread timer ADR-0006 requires. Each
// tick pulls: replies and events from the engine, one peak per attached
// meter, and -- at a quarter of the rate -- one frame of the state block,
// the transport and every track's flags from the same publish. Nothing pushes
// into it; the engine is another process (ADR-0007 §3) and the only way in
// is EngineAdapter, the seam M4 replaces.
//
// Text properties are re-published only when their value changes, and the
// meters get no properties at all: a meter update is a C++ call plus a
// scheduled redraw, never a signal (ADR-0006).
#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "bounce_outcome.h"
#include "engine_adapter.h"
#include "hw_outputs.h"
#include "meter_feed.h"
#include "strip_peaks.h"
#include "key_router.h"
#include "keymap_profiles.h"

class QQuickWindow;

namespace sonora::ui {

class MeterItem;

// Per-tick cost, for --measure. Pre-sized, written on the GUI thread only.
struct TickStats {
    std::vector<int64_t> tick_ns;
    std::vector<int64_t> interval_ns;
};

class ShellModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(int trackCount READ trackCount NOTIFY engineFormatChanged)
    Q_PROPERTY(QString formatText READ formatText NOTIFY engineFormatChanged)
    Q_PROPERTY(QString profileName READ profileName NOTIFY keymapChanged)
    // The profiles the operator can switch to: {name, file, error, current}
    // each, `error` naming why a file is refused (keymap_profiles.h).
    Q_PROPERTY(QVariantList profiles READ profiles NOTIFY keymapChanged)
    // Pro Tools' Commands Keyboard Focus, and whether this profile has any
    // key it gates (the a-z button is shown only then).
    Q_PROPERTY(bool commandsFocus READ commandsFocus NOTIFY keymapChanged)
    Q_PROPERTY(bool focusKeys READ focusKeys NOTIFY keymapChanged)
    // Logic's Cycle: the profile binds transport.toggle_cycle, one switch for
    // loop playback and loop record, so the Transport window shows one button
    // where Pro Tools' shows Loop and Loop Rec (ADR-0016, update "loop record
    // as a record mode").
    Q_PROPERTY(bool cycleMode READ cycleMode NOTIFY keymapChanged)
    Q_PROPERTY(QString transportText READ transportText NOTIFY transportChanged)
    Q_PROPERTY(bool recording READ recording NOTIFY transportChanged)
    // Record armed, waiting for Play; and the command the Record button
    // sends: transport.record_ready when the profile binds it (Pro Tools),
    // transport.record otherwise (Logic starts the take at once).
    Q_PROPERTY(bool recordReady READ recordReady NOTIFY transportChanged)
    // ADR-0394: the engine's flags, never the press.
    Q_PROPERTY(bool monitorMute READ monitorMute NOTIFY transportChanged)
    Q_PROPERTY(bool monitorMono READ monitorMono NOTIFY transportChanged)
    Q_PROPERTY(bool lowLatency READ lowLatency NOTIFY transportChanged)
    Q_PROPERTY(QString recordCommand READ recordCommand NOTIFY keymapChanged)
    // Why Record was refused (no armed track, no inputs), held until the
    // next Record, Stop or a take that starts; not the 2.5 s status line.
    Q_PROPERTY(QString recordRefusal READ recordRefusal NOTIFY transportChanged)
    Q_PROPERTY(QString clockText READ clockText NOTIFY transportChanged)
    Q_PROPERTY(int take READ take NOTIFY transportChanged)
    Q_PROPERTY(int xruns READ xruns NOTIFY transportChanged)
    Q_PROPERTY(int overruns READ overruns NOTIFY transportChanged)
    Q_PROPERTY(bool stale READ stale NOTIFY transportChanged)
    Q_PROPERTY(QString healthText READ healthText NOTIFY transportChanged)
    Q_PROPERTY(QList<bool> armed READ armed NOTIFY tracksChanged)
    // Per track: an insert widened this mono track; it plays stereo (ADR-0367).
    Q_PROPERTY(QList<bool> stereoOut READ stereoOut NOTIFY tracksChanged)
    Q_PROPERTY(bool engineAlive READ engineAlive NOTIFY engineAliveChanged)
    // While the engine is not alive, why the link is down if the backend
    // knows (EngineAdapter::link_error), capitalised: the version refusal
    // among others.
    Q_PROPERTY(QString linkErrorText READ linkErrorText NOTIFY engineAliveChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)
    Q_PROPERTY(QStringList notices READ notices NOTIFY noticesChanged)
    // What the operator must act on, in red: why the backend stopped, why
    // the take stopped writing, why no input is connected. Empty when
    // nothing is wrong.
    Q_PROPERTY(QString alertText READ alertText NOTIFY alertChanged)
    // Takes on disk the open session does not name, as the engine offers
    // them (api::EventKind::RecoveryOffer): one line per take, saying where
    // it would go. Empty when none is offered. Held until the operator
    // places or leaves them; a refusal of either stays under it.
    Q_PROPERTY(QStringList recoveryOffer READ recoveryOffer NOTIFY recoveryChanged)
    Q_PROPERTY(int recoveryCount READ recoveryCount NOTIFY recoveryChanged)
    // A consolidate render (api::EventKind::Consolidate, ADR-0031 §6.1): its
    // progress while it runs, and a failure or a refusal held until dismissed,
    // not the status line that clears.
    Q_PROPERTY(QString consolidateText READ consolidateText NOTIFY consolidateChanged)
    Q_PROPERTY(bool consolidateFailed READ consolidateFailed NOTIFY consolidateChanged)
    Q_PROPERTY(bool consolidateRunning READ consolidateRunning NOTIFY consolidateChanged)
    Q_PROPERTY(QString recoveryRefusal READ recoveryRefusal NOTIFY recoveryChanged)
    // The round trip takes are compensated by, and the loopback probe
    // (api::EventKind::Latency, ADR-0019 update of 2026-10-26), for the
    // Latency window. `latencyKnown` false: the engine has said nothing of
    // it. `latencyRefusal` holds the last latency.* refusal until the next
    // latency action, as the recovery offer's does.
    Q_PROPERTY(bool latencyKnown READ latencyKnown NOTIFY latencyChanged)
    Q_PROPERTY(int latencyFrames READ latencyFrames NOTIFY latencyChanged)
    Q_PROPERTY(QString latencyMs READ latencyMs NOTIFY latencyChanged)
    Q_PROPERTY(QString latencySource READ latencySource NOTIFY latencyChanged)
    Q_PROPERTY(bool latencyMeasuring READ latencyMeasuring NOTIFY latencyChanged)
    Q_PROPERTY(bool latencyFailed READ latencyFailed NOTIFY latencyChanged)
    Q_PROPERTY(QString latencyResult READ latencyResult NOTIFY latencyChanged)
    Q_PROPERTY(int latencyOutputs READ latencyOutputs NOTIFY latencyChanged)
    Q_PROPERTY(QString latencyRefusal READ latencyRefusal NOTIFY latencyChanged)
    // Bounce Mix (api::EventKind::Bounce, protocol 49), for the Bounce
    // window. `bounceAvailable`: the engine announced "mix.bounce".
    // `bounceState` is -1 before any bounce, else an api::BounceState;
    // `bounceProgress` runs 0..1. How a bounce ended is a held notice (in
    // `notices`) until dismissBounce() or the next bounce, not the status
    // line; `bounceRefusal` holds a mix.bounce refusal until the next action.
    Q_PROPERTY(bool bounceAvailable READ bounceAvailable NOTIFY bounceChanged)
    Q_PROPERTY(int bounceState READ bounceState NOTIFY bounceChanged)
    Q_PROPERTY(bool bounceRunning READ bounceRunning NOTIFY bounceChanged)
    Q_PROPERTY(qreal bounceProgress READ bounceProgress NOTIFY bounceChanged)
    Q_PROPERTY(QString bounceResult READ bounceResult NOTIFY bounceChanged)
    Q_PROPERTY(QString bounceRefusal READ bounceRefusal NOTIFY bounceChanged)
    // Render in place (api::EventKind::Render, protocol 56): Track Freeze,
    // Commit and Process Selection. `renderAvailable`: the engine announced
    // "track.render". `renderNotice` is how the last one ended or why one was
    // refused, held in the footer until dismissRender() or the next render,
    // not on the status line.
    Q_PROPERTY(bool renderAvailable READ renderAvailable NOTIFY renderChanged)
    // "track.render.insert": Process Selection through one insert (ADR-0087).
    Q_PROPERTY(bool renderInsertAvailable READ renderInsertAvailable NOTIFY renderChanged)
    // Track > Combine to Stereo and Split to Mono (ADR-0279): offered only
    // when the engine announces track.stereo_combine. Read with the render
    // capabilities, so it follows the same Hello.
    Q_PROPERTY(bool stereoCombineAvailable READ stereoCombineAvailable NOTIFY renderChanged)
    Q_PROPERTY(bool renderRunning READ renderRunning NOTIFY renderChanged)
    Q_PROPERTY(qreal renderProgress READ renderProgress NOTIFY renderChanged)
    Q_PROPERTY(QString renderNotice READ renderNotice NOTIFY renderChanged)
    Q_PROPERTY(QStringList helpEntries READ helpEntries NOTIFY keymapChanged)
    Q_PROPERTY(QString renderPath READ renderPath NOTIFY renderPathChanged)
    Q_PROPERTY(bool softwareRendering READ softwareRendering NOTIFY renderPathChanged)
    Q_PROPERTY(bool metersAvailable READ metersAvailable NOTIFY renderPathChanged)
    Q_PROPERTY(int meterHz READ meterHz NOTIFY renderPathChanged)
    // The strips' highest levels in numbers (strip_peaks.h).
    Q_PROPERTY(sonora::ui::StripPeaks* stripPeaks READ stripPeaks CONSTANT)

public:
    ShellModel(EngineAdapter& engine, KeyRouter& router, QObject* parent = nullptr);
    // For a screenshot scene that scripts the fake engine behind it.
    EngineAdapter& engineAdapter() { return engine_; }

    // Starts the tick. `hz` is the meter rate; ADR-0006 allows lowering it
    // to protect the callback, never raising the cost of a frame.
    void start(int hz);
    void setMeterHz(int hz);
    // Keys typed into `window` go through the router, all of them: the
    // profile, not Qt's focus chain, decides what Space and Tab do.
    void routeKeysFrom(QQuickWindow* window);
    // Whether key events carry XKB keycodes (qt_keys.h). Read from the
    // platform; the offscreen platform has no keyboard, so a test that sends
    // XKB keycodes says so here.
    void setScanCodesAreXkb(bool xkb) { xkb_scan_codes_ = xkb; }
    bool scanCodesAreXkb() const { return xkb_scan_codes_; }
    void addNotice(const QString& n);
    // The close button on a held notice in the footer.
    Q_INVOKABLE void dismissNotice(int index);
    // Why the last File > Open did not happen. Held, since the operator
    // asked for a session and may look away before a status line clears;
    // replaced by the next refusal and taken away by the next Open (empty).
    void setOpenNotice(const QString& n);
    // The key map's own notices -- a refused profile, the essentials
    // repaired -- which a profile switch replaces rather than piles up. The
    // essentials' are kept apart: a new engine's Hello replaces those alone.
    void setKeymapNotices(const QStringList& profile, const QStringList& essentials = {});

    // The profile switch. `remember` records a choice for the next start
    // and says why it could not; empty, nothing is remembered.
    using Remember = std::function<bool(const std::string& file, std::string& why)>;
    void setProfiles(std::vector<ProfileEntry> entries, std::string current, Remember remember);
    // A reply for `command` goes to `hook` as well as to the status line: one
    // consumer of the engine's reply stream, observed, never a second poller.
    // For a panel that waits on its own command (the Note Pitch render);
    // called on the interface thread.
    using ReplyHook = std::function<void(const CommandOutcome&)>;
    void setReplyHook(const std::string& command, ReplyHook hook) {
        reply_hooks_[command] = std::move(hook);
    }
    // The hook now installed for `command`, to be called after one's own when
    // two windows wait on the same command; empty when none.
    ReplyHook replyHook(const std::string& command) const {
        const auto it = reply_hooks_.find(command);
        return it == reply_hooks_.end() ? ReplyHook{} : it->second;
    }
    // The owner of a hook's target removes it before the target goes.
    void clearReplyHook(const std::string& command) { reply_hooks_.erase(command); }
    // Mix Balance's own mix.bounce requests (ADR-0315): a refusal of one is
    // that window's held notice, not the Bounce window's.
    void setBounceReplyOwner(std::function<bool(uint64_t seq)> owns) { bounce_owned_ = std::move(owns); }
    // Whether the engine attached now runs `id` (its Hello's commands).
    bool engineRuns(const std::string& id) const {
        const std::vector<std::string>& have = router_.engineCommands();
        return std::find(have.begin(), have.end(), id) != have.end();
    }
    // From the render-path probe, on the GUI thread.
    void setRenderPath(const QString& text, bool software, bool meters_available);

    void attachMeter(MeterItem* m);
    void detachMeter(MeterItem* m);
    void setMeterPoint(MeterPoint p);
    // From the Mix window's Pre/Post toggle.
    Q_INVOKABLE void setMeterPostFader(bool post) {
        setMeterPoint(post ? MeterPoint::Post : MeterPoint::Pre);
    }
    MeterPoint meterPoint() const { return meter_point_; }
    StripPeaks* stripPeaks() { return &strip_peaks_; }
    int attachedMeters() const { return static_cast<int>(meters_.size()); }
    // For --no-meters, the baseline a measurement subtracts.
    void hideMeters();

    // The clock engine_alive() is asked against: monotonic nanoseconds, the
    // heartbeat's clock. Tests substitute their own.
    using Clock = std::function<uint64_t()>;
    void setClock(Clock c) { now_ns_ = std::move(c); }

    // Called every tick with the engine's transport, after the meters: the
    // Edit window's playhead. A C++ call, never a signal (ADR-0006).
    using TransportSink = std::function<void(const TransportSnapshot&, bool alive)>;
    void setTransportSink(TransportSink s) { transport_sink_ = std::move(s); }
    // Called every tick after the transport sink, with the tick's frame and
    // the input peaks read in it: while the engine records, every armed
    // track's is read this tick, meter on screen or not, so the take drawn
    // growing on its lane (LiveTake) has no gap. `peaks[i]` is engine track
    // i's and means nothing for a track that is not armed.
    using LiveTakeSink =
        std::function<void(const EngineFrame&, const std::vector<float>& peaks, bool alive)>;
    void setLiveTakeSink(LiveTakeSink s) { live_take_sink_ = std::move(s); }
    // One read of the engine's transport now, between ticks: a command that
    // stamps the playhead (marker.add while rolling) takes it from here, as
    // the last tick's reading is up to a tick and a period behind. False when
    // the engine is not alive or the read is stale; `out` then says nothing.
    bool readTransport(TransportSnapshot& out);
    // The varispeed ratio last sent, by a key, the field or half speed.
    double varispeed() const { return varispeed_; }

    // The insert slots' view of the engine (ADR-0012 §8), each a C++ call
    // from the tick: a new plugin catalog when one arrives; a PluginFault,
    // by insert id, empty text clearing it; and the state block's frame at
    // the state rate (a quarter of the ticks), for insert flags and the
    // delay compensation. Faults go to the slot, not to the notice list.
    struct PluginSinks {
        std::function<void(const api::PluginCatalog&)> catalog;
        std::function<void(uint64_t insert, const std::string& text)> fault;
        std::function<void(const EngineFrame&, bool alive)> frame;
        // One frame of a plugin's telemetry (ADR-0057), as the engine sent it.
        std::function<void(const api::PluginTelemetry&)> telemetry;
        // A PluginEditor event (ADR-0088), for the insert panel's banner.
        std::function<void(const EngineEvent&)> editor;
    };
    void setPluginSinks(PluginSinks s) { plugin_sinks_ = std::move(s); }
    // The master's loudness (LoudnessModel), at the state rate, alive or
    // not: a dead engine's reading is "no data", not the last one.
    using LoudnessSink = std::function<void(const EngineFrame&, bool alive)>;
    void setLoudnessSink(LoudnessSink s) { loudness_sink_ = std::move(s); }

    // Measurement hooks; null when not measuring.
    void setTickStats(TickStats* s) { stats_ = s; }

    // The inputs, read as "N tracks" by Preferences and the latency window;
    // the engine's track_count is its capacity (ADR-0271). An engine older
    // than that sent no input_count apart from its tracks.
    int trackCount() const {
        const EngineInfo& i = engine_.info();
        return static_cast<int>(i.input_count != 0 ? std::min(i.input_count, i.track_count)
                                                   : i.track_count);
    }
    QString formatText() const;
    QString profileName() const;
    QString transportText() const { return transport_text_; }
    bool recording() const { return recording_; }
    bool recordReady() const { return record_ready_; }
    bool monitorMute() const { return monitor_mute_; }
    bool monitorMono() const { return monitor_mono_; }
    bool lowLatency() const { return low_latency_; }
    QString recordCommand() const;
    // The active profile's chord for `command` as written in the file, or ""
    // when it has none; for tooltips. Bind it together with `profileName`.
    Q_INVOKABLE QString keyFor(const QString& command) const;
    QString recordRefusal() const { return record_refusal_; }
    QString clockText() const { return clock_text_; }
    int take() const { return take_; }
    int xruns() const { return xruns_; }
    int overruns() const { return overruns_; }
    bool stale() const { return stale_; }
    QString healthText() const { return health_text_; }
    QList<bool> armed() const { return armed_; }
    QList<bool> stereoOut() const { return stereo_out_; }
    bool engineAlive() const { return alive_; }
    QString linkErrorText() const { return link_error_; }
    QString statusText() const { return status_; }
    QStringList notices() const { return notices_; }
    QString alertText() const { return alert_text_; }
    QStringList recoveryOffer() const { return recovery_offer_; }
    int recoveryCount() const { return recovery_count_; }
    QString recoveryRefusal() const { return recovery_refusal_; }
    // What a RecoveryOffer event does: the screenshot scene's way in, as
    // the demo's engine has no takes on disk.
    void showRecoveryOffer(const QString& text, int count);
    // What a Consolidate event does: the screenshot scene's way in.
    void showConsolidate(const QString& text, bool failed, bool running) {
        holdConsolidate(text, failed, running);
    }
    bool latencyKnown() const { return latency_known_; }
    int latencyFrames() const { return latency_frames_; }
    QString latencyMs() const;
    QString latencySource() const;
    bool latencyMeasuring() const { return latency_status_ == api::LatencyStatus::Measuring; }
    bool latencyFailed() const;
    QString latencyResult() const { return latency_result_; }
    int latencyOutputs() const { return latency_outputs_; }
    // The outputs the engine opened, from its Hello (0 when it did not say).
    int deviceOutputs() const { return static_cast<int>(engine_.info().output_count); }
    // The device's outputs, their names and the device, from its Hello and device changes.
    DeviceOutputs deviceOutputInfo() const {
        return {static_cast<int>(engine_.info().output_count), engine_.info().output_names, engine_.info().device};
    }
    QString latencyRefusal() const { return latency_refusal_; }
    QString consolidateText() const { return consolidate_text_; }
    bool consolidateFailed() const { return consolidate_failed_; }
    bool consolidateRunning() const { return consolidate_running_; }
    Q_INVOKABLE void dismissConsolidate() { holdConsolidate(QString(), false, false); }
    // The Latency window's buttons: latency.measure on out_`output` and
    // in_`input` (from 1), latency.cancel, latency.set. Each takes away the
    // refusal held from the last one.
    Q_INVOKABLE void measureLatency(int output, int input);
    Q_INVOKABLE void cancelLatency();
    Q_INVOKABLE void setLatency(int frames);
    Q_PROPERTY(bool stemsAvailable READ stemsAvailable NOTIFY bounceChanged)
    bool bounceAvailable() const;
    int bounceState() const { return bounce_state_; }
    bool bounceRunning() const { return bounce_state_ == 0; }
    qreal bounceProgress() const { return bounce_progress_; }
    QString bounceResult() const { return bounce_notice_; }
    QString bounceRefusal() const { return bounce_refusal_; }
    // The Bounce window's buttons: mix.bounce of the whole session (the end
    // of the last region), mix.bounce_cancel, and the notice put away.
    // `target_lufs` only counts when `normalise` is on.
    // `file` is bwf, wav, aiff, flac, opus or ogg; `bits` 16, 24 or 32
    // (float); `rate` 0 for the session's; `dither` auto, none, tpdf or
    // shaped; `kbps` the Opus/Ogg bitrate, 0 for 128 (bounce_request.h).
    Q_INVOKABLE void startBounce(bool real_time, const QString& file, int bits, int rate,
                                 const QString& dither, bool normalise, qreal target_lufs,
                                 const QString& name, int kbps = 0, qlonglong start = 0,
                                 qlonglong end = 0, qlonglong preroll = 0);
    // Export Stems (ADR-0085): the same window's second section; defined in
    // shell_model_stems.h. `by` is "track" or "output"; `track_ids` empty = all.
    bool stemsAvailable() const;
    Q_INVOKABLE void startStems(bool real_time, const QString& by, const QVariantList& track_ids,
                                const QString& file, int bits, int rate, const QString& dither,
                                const QString& name, int kbps = 0);
    // Bounce Source (ADR-0263), shell_model_bounce_source.h: startBounce plus
    // `vbr` (-1: CBR; 0 or 2: MP3 VBR quality), `source` main, output or
    // tracks, its `ids`, and `each` for one file per id. The capability gates
    // the window's source rows.
    Q_PROPERTY(bool bounceSourceAvailable READ bounceSourceAvailable NOTIFY bounceChanged)
    bool bounceSourceAvailable() const;
    // ADR-0302: the engine honours mix.bounce's preroll= ("mix.bounce.range");
    // `start`, `end` and `preroll` (frames) of both startBounce functions are
    // the RANGE block's, 0 for the whole session.
    Q_PROPERTY(bool bounceRangeAvailable READ bounceRangeAvailable NOTIFY bounceChanged)
    bool bounceRangeAvailable() const;
    Q_INVOKABLE void startBounceFrom(bool real_time, const QString& file, int bits, int rate,
                                     const QString& dither, bool normalise, qreal target_lufs,
                                     const QString& name, int kbps, int vbr, const QString& source,
                                     const QVariantList& ids, bool each, qlonglong start = 0,
                                     qlonglong end = 0, qlonglong preroll = 0);
    // ADR-0305: the engine announced "mix.bounce.offline_inserts", so Offline
    // runs plug-in inserts in render hosts. Without it Offline is only for a
    // session with no active insert.
    Q_PROPERTY(bool bounceInsertsOffline READ bounceInsertsOffline NOTIFY bounceChanged)
    bool bounceInsertsOffline() const;
    // How many times faster than real time the running offline bounce renders
    // (shell_model_bounce_speed.cpp); 0 while unknown or in real time.
    Q_PROPERTY(qreal bounceSpeed READ bounceSpeed NOTIFY bounceChanged)
    qreal bounceSpeed() const { return bounce_speed_; }
    // The wall clock in seconds the speed is measured with; tests inject one.
    void setBounceClock(std::function<double()> clock) { bounce_clock_ = std::move(clock); }
    Q_INVOKABLE void cancelBounce();
    Q_INVOKABLE void dismissBounce();
    // The result of the last bounce (ADR-0306, shell_model_bounce_result.cpp).
    // `bounceResultKind` is "" before one ends, else ok, relative, dropouts,
    // stopped, failed, cancelled, stems or unreadable (bounce_outcome.h): a
    // file with dropouts is never "ok". `bounceResultPath` is the file's
    // absolute path (stems: the folder's), `bounceResultFolder` the folder to
    // open, both empty when not known. `bounceDropouts` lists {text, time,
    // word, why, frame}; `bounceDropoutNote` says when the list is cut.
    // `bounceStopOnDropout` is sent only for a real-time bounce, and only to an
    // engine that announced "mix.bounce.dropouts". `bounceOpenNote` holds what
    // the last Open or Copy had to say, until the next action.
    Q_PROPERTY(QString bounceResultKind READ bounceResultKind NOTIFY bounceChanged)
    Q_PROPERTY(QString bounceResultTitle READ bounceResultTitle NOTIFY bounceChanged)
    Q_PROPERTY(QString bounceResultPath READ bounceResultPath NOTIFY bounceChanged)
    Q_PROPERTY(QString bounceResultFolder READ bounceResultFolder NOTIFY bounceChanged)
    Q_PROPERTY(int bounceDropoutCount READ bounceDropoutCount NOTIFY bounceChanged)
    Q_PROPERTY(QVariantList bounceDropouts READ bounceDropouts NOTIFY bounceChanged)
    Q_PROPERTY(QString bounceDropoutNote READ bounceDropoutNote NOTIFY bounceChanged)
    // The file's loudness and true peak, and why it is under the target.
    Q_PROPERTY(QString bounceMeasureText READ bounceMeasureText NOTIFY bounceChanged)
    Q_PROPERTY(QString bounceShortText READ bounceShortText NOTIFY bounceChanged)
    Q_PROPERTY(bool bounceDropoutsAvailable READ bounceDropoutsAvailable NOTIFY bounceChanged)
    Q_PROPERTY(bool bounceStopOnDropout READ bounceStopOnDropout WRITE setBounceStopOnDropout
                   NOTIFY bounceChanged)
    Q_PROPERTY(bool bounceCanAgain READ bounceCanAgain NOTIFY bounceChanged)
    Q_PROPERTY(QString bounceOpenNote READ bounceOpenNote NOTIFY bounceChanged)
    Q_PROPERTY(bool bounceCopied READ bounceCopied NOTIFY bounceChanged)
    // Where the bounced files go, for the window's sentence: the session's
    // Bounced Files folder with HOME shortened to ~, empty until the engine
    // has announced the session folder.
    Q_PROPERTY(QString bounceFilesFolder READ bounceFilesFolder NOTIFY bounceChanged)
    QString bounceFilesFolder() const;
    QString bounceResultKind() const { return bounce_outcome_.kindWord(); }
    QString bounceResultTitle() const { return bounce_outcome_.title(); }
    QString bounceResultPath() const;
    QString bounceResultFolder() const;
    int bounceDropoutCount() const { return bounce_outcome_.dropoutCount(); }
    QVariantList bounceDropouts() const { return bounce_outcome_.dropouts(); }
    QString bounceDropoutNote() const { return bounce_outcome_.listNote(); }
    QString bounceMeasureText() const { return bounce_outcome_.measureText(); }
    QString bounceShortText() const { return bounce_outcome_.shortText(); }
    bool bounceDropoutsAvailable() const;
    bool bounceStopOnDropout() const { return bounce_stop_on_dropout_; }
    void setBounceStopOnDropout(bool on);
    bool bounceCanAgain() const;
    QString bounceOpenNote() const { return bounce_open_note_; }
    bool bounceCopied() const { return bounce_copied_; }
    // Re-submits the last bounce's options and name.
    Q_INVOKABLE void bounceAgain();
    // Show a folder, or select a file in the file manager. Both check the path
    // against the session folder first and never run the file; false with
    // `bounceOpenNote` set when refused or when no file manager is there.
    Q_INVOKABLE bool revealPath(const QString& folder);
    Q_INVOKABLE bool revealFile(const QString& file);
    Q_INVOKABLE void copyToClipboard(const QString& text);
    // Seams for a test and for an appliance: the desktop's answers.
    void setFileManager(std::function<bool(const QString&)> open_folder,
                        std::function<bool(const QString&)> show_file) {
        open_folder_ = std::move(open_folder);
        show_file_ = std::move(show_file);
    }
    void setSessionRoot(const QString& folder);
    bool renderAvailable() const;
    bool renderInsertAvailable() const;
    bool stereoCombineAvailable() const;
    bool renderRunning() const { return render_state_ == 0; }
    qreal renderProgress() const { return render_progress_; }
    QString renderNotice() const { return render_notice_; }
    // track.render_cancel, and the notice put away.
    Q_INVOKABLE void cancelRender();
    Q_INVOKABLE void dismissRender();
    // A refusal that came back for a render command, or one made before it
    // left: held as the end of a render is.
    void holdRenderNotice(const QString& text);
    QStringList helpEntries() const;
    QVariantList profiles() const;
    bool commandsFocus() const { return router_.commandsFocus(); }
    bool focusKeys() const { return router_.hasFocusKeys(); }
    bool cycleMode() const;

    // Switches to the profile in `file` ("" for the built-in default), as
    // listed in `profiles`. A file that no longer loads is refused, loudly,
    // and the keys stay as they were: the operator is never left on a
    // half-loaded map, nor moved to the default behind their back.
    Q_INVOKABLE void useProfile(const QString& file);
    QString renderPath() const { return render_path_; }
    // Screenshot mode hides the rig's own missing GPU, not the product's.
    bool softwareRendering() const { return software_ && !capture_mode_; }
    void setCaptureMode(bool on);
    bool metersAvailable() const { return meters_available_; }
    int meterHz() const { return hz_; }

    // The same path as a key, for a click: the arm button sends exactly what
    // the profile's arm key would.
    Q_INVOKABLE void invoke(const QString& command, int target);
    // A click on a track's R button, as Pro Tools reads its modifiers: alone
    // it toggles the track; Alt arms every track, or disarms every track
    // when the clicked one is armed; Shift (with or without Alt) gives the
    // `selected` tracks the clicked track's new state; Ctrl toggles the
    // track's Record Safe (ADR-0245). Each is the command a key would send,
    // so the refusals are the same.
    Q_INVOKABLE void armClick(int track, int modifiers, const QList<int>& selected);
    // The same with the value a dialog asked for (Repeat's count). True when
    // it ran, so the dialog closes; on a refusal the reason is on the status
    // line and the dialog stays open to correct it.
    Q_INVOKABLE bool invokeWith(const QString& command, int target, const QString& argument);
    // Whether this build can run `command`, for drawing a control as
    // unavailable instead of letting it look live.
    Q_INVOKABLE bool implemented(const QString& command) const {
        return router_.implemented(command.toStdString());
    }
    // A line for the status line, from anything that is not a key: a
    // refused mouse gesture, say.
    Q_INVOKABLE void say(const QString& message);
    // While a text field has the keyboard (the plugin chooser's search),
    // keys go to it and not to the profile: typing "s" there must not
    // solo a track. The field sets this on focus and clears it on leaving,
    // and must leave on Escape and Return, so the profile is never locked out.
    Q_INVOKABLE void setTextEntry(bool on) { text_entry_ = on; }
    bool textEntry() const { return text_entry_; }

    // Where `db` sits on a meter of height `h`, in the meter's coordinates,
    // so the scale labels beside the meters use the meters' own mapping.
    Q_INVOKABLE qreal scaleY(qreal db, qreal h) const;
    Q_INVOKABLE QList<qreal> scaleMarks() const;

    // Runs one tick now. The timer calls this; tests call it directly.
    void tick();
    // A chord from the keyboard, as the event filter hands it in.
    void routeChord(const KeyChord& chord) {
        // Escape under a held pan or fader puts the control back; it is not
        // the profile's key then (the engine heard the hold, nothing is saved).
        if (hold_cancel_ && chord.key == "escape" && chord.mods == kModNone && hold_cancel_()) {
            return;
        }
        // The filter takes every key before a focused item can, so a panel's
        // own Escape handler never runs: the panel's close is asked here.
        if (escape_dismiss_ && chord.key == "escape" && chord.mods == kModNone && escape_dismiss_()) {
            return;
        }
        // An open panel may take a command as its own (Select All over its
        // notes); asked by command, so every profile's key for it works.
        if (panel_command_ && !router_.sequencePending()) {
            const Binding* bound = router_.map().resolve(chord);
            // A Commands Keyboard Focus key with focus off is not that
            // command for a panel either: the router says so.
            const bool live = bound != nullptr &&
                              (!needs_commands_focus(*bound) || router_.commandsFocus());
            if (live && panel_command_(bound->command)) return;
        }
        report(router_.route(chord));
    }
    void setPanelCommand(std::function<bool(const std::string&)> claim) {
        panel_command_ = std::move(claim);
    }
    // True when Escape closed the topmost panel (the insert chooser or panel).
    void setEscapeDismiss(std::function<bool()> dismiss) { escape_dismiss_ = std::move(dismiss); }
    // True when Escape ended a hold the hand had on a control.
    void setHoldCancel(std::function<bool()> cancel) { hold_cancel_ = std::move(cancel); }
    // How long a status message stays up; a test sets it to 0 to expire one
    // at the next tick without waiting.
    void setStatusHoldNs(int64_t ns) { status_hold_ns_ = ns; }

signals:
    // Ctrl, Alt or Shift pressed or let go (ADR-0368): a drag in the hand
    // follows the keys even while the pointer is still.
    void keyModifiersChanged(bool ctrl, bool alt, bool shift);
    void varispeedChanged();
    // The engine's SessionFolder (ADR-0018 §4): where the open session's
    // takes are written, an absolute path; `untitled`: kFolderUntitled.
    void sessionFolder(const QString& path, bool untitled);
    // A loop preview stopped (api::LoopPreviewEnd as `why`), for the Loops panel.
    void loopPreviewEnded(quint32 why, const QString& path);
    // A new engine's Hello with another sample rate, buffer size or track
    // count: trackCount and formatText changed, and what was sized from them
    // here (the meters' peaks, the arm buttons, the clock) already follows.
    void engineFormatChanged();
    void transportChanged();
    void tracksChanged();
    void engineAliveChanged();
    void statusChanged();
    // Every say(), the same message again included: the toasts count repeats.
    void said(const QString& message);
    void noticesChanged();
    void alertChanged();
    void recoveryChanged();
    void latencyChanged();
    void consolidateChanged();
    void bounceChanged();
    void renderChanged();
    void renderPathChanged();
    void keymapChanged();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void report(const RouteResult& r);
    void followVarispeed(const std::string& argument);
    // A latency.* command, its refusal held in the window.
    void latencyCommand(const char* command, const QString& argument);
    void holdLatencyRefusal(const QString& why);
    void holdConsolidate(const QString& text, bool failed, bool running);
    void holdBounceRefusal(const QString& why);
    void setBounceNotice(const QString& text);
    std::string bounceArgument(api::BounceOptions& o, bool real_time);
    void holdOpenNote(const QString& note, bool copied = false);
    void holdRecordRefusal(const QString& why);
    static bool isRecordCommand(const std::string& c);
    static bool clearsRecordRefusal(const std::string& c);
    // `read_frame` false: tick() has just read frame_.
    void refreshState(bool read_frame = true);
    void feedMeter(MeterItem* m, bool alive, float dt);
    void takeEvents();
    // A new Hello with another command list: the router follows it.
    void followEngineCommands();
    // A new Hello with another format or track count: resize and say so.
    void followEngineFormat();
    // The format and track count sized for; a reconnect compares against it.
    uint32_t sized_rate_ = 0;
    uint32_t sized_buffer_ = 0;
    uint32_t sized_tracks_ = 0;

    EngineAdapter& engine_;
    KeyRouter& router_;
    QTimer timer_;
    QElapsedTimer clock_;
    int64_t last_tick_ns_ = -1;
    int hz_ = 60;
    unsigned tick_count_ = 0;
    std::vector<MeterItem*> meters_;
    MeterFeed feed_;
    StripPeaks strip_peaks_;
    // Pre until the mixer exposes the choice: the existing shell tests read
    // input peaks through their fake, which has no post-fader data.
    MeterPoint meter_point_ = MeterPoint::Pre;
    TransportSink transport_sink_;
    LiveTakeSink live_take_sink_;
    PluginSinks plugin_sinks_;
    LoudnessSink loudness_sink_;
    api::PluginCatalog catalog_;   // kept, so taking one reuses its storage
    std::vector<api::PluginTelemetry> telemetry_;   // likewise
    std::vector<CommandOutcome> replies_;
    std::map<std::string, ReplyHook> reply_hooks_;
    std::function<bool(uint64_t seq)> bounce_owned_;
    std::vector<EngineEvent> events_;
    EngineFrame frame_;
    // readTransport()'s own, so a read between ticks never changes the
    // frame refreshState() draws.
    EngineFrame now_frame_;
    TickStats* stats_ = nullptr;
    Clock now_ns_;
    bool xkb_scan_codes_ = false;
    bool text_entry_ = false;
    std::function<bool()> hold_cancel_;
    std::function<bool()> escape_dismiss_;
    std::function<bool(const std::string&)> panel_command_;
    bool seen_focus_ = true;
    QStringList keymap_notices_;      // profile_notices_, then essentials_notices_
    QStringList profile_notices_;     // a refused profile, a choice not remembered
    QStringList essentials_notices_;  // ensure_essentials(): redone on a new Hello
    std::vector<ProfileEntry> profiles_;
    std::string profile_file_;
    Remember remember_;

    QString transport_text_ = QStringLiteral("STOP");
    bool recording_ = false;
    bool record_ready_ = false;
    bool monitor_mute_ = false, monitor_mono_ = false, low_latency_ = false;
    QString record_refusal_;
    QString clock_text_ = QStringLiteral("00:00:00.000");
    int take_ = 0;
    int xruns_ = 0;
    int overruns_ = 0;
    bool stale_ = false;
    QString health_text_;
    QList<bool> armed_;
    QList<bool> stereo_out_;
    bool alive_ = false;
    QString link_error_;
    QString status_;
    int64_t status_until_ns_ = 0;
    // As at the tty: long enough to read, short enough not to be furniture.
    int64_t status_hold_ns_ = 2'500'000'000;
    QStringList notices_;
    QString held_now_;   // the notice added since the last report()
    double varispeed_ = 1.0;
    QString open_notice_;
    QString fatal_;
    QString take_failed_;
    QString inputs_missing_;
    QString alert_text_;
    QStringList recovery_offer_;
    int recovery_count_ = 0;
    QString recovery_refusal_;
    bool latency_known_ = false;
    int latency_frames_ = 0;
    api::LatencySource latency_source_ = api::LatencySource::None;
    api::LatencyStatus latency_status_ = api::LatencyStatus::Idle;
    QString latency_result_;
    int latency_outputs_ = 0;
    QString latency_refusal_;
    QString consolidate_text_;
    bool consolidate_failed_ = false;
    bool consolidate_running_ = false;
    bool bounce_is_stems_ = false;   // the export under way or last ended is mix.stems
    int bounce_state_ = -1;
    qreal bounce_progress_ = 0.0;
    void noteBounceStart(bool real_time, qlonglong start, qlonglong end, qlonglong preroll);
    void noteBounceProgress(bool running);
    std::function<double()> bounce_clock_;
    bool bounce_offline_ = false;
    double bounce_seconds_ = 0.0;   // audio the whole bounce renders, 0: unknown
    double bounce_t0_ = -1.0;
    qreal bounce_speed_ = 0.0;
    QString bounce_notice_;    // the held notice standing in notices_, if any
    QString bounce_refusal_;
    BounceOutcome bounce_outcome_;
    QString session_root_;       // the engine's SessionFolder, what a revealed path must lie in
    QString bounce_open_note_;
    bool bounce_copied_ = false;
    bool bounce_stop_on_dropout_ = false;
    std::string last_bounce_argument_;   // what Bounce again sends
    std::function<bool(const QString&)> open_folder_;
    std::function<bool(const QString&)> show_file_;
    int render_state_ = -1;   // -1 before any render, else an api::RenderState
    qreal render_progress_ = 0.0;
    QString render_notice_;
    QString render_path_ = QStringLiteral("not yet known");
    bool software_ = false;
    bool capture_mode_ = false;
    bool meters_available_ = true;
};

}  // namespace sonora::ui

#include "shell_model_bounce_source.h"
#include "shell_model_stems.h"
