// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Edit and Mix windows' view of the session, for QML. It owns the
// EditController, installs the interface's editing commands in the key
// router, and tells the scene-graph items when to rebuild.
//
// It holds a TimelineDocument (the model seam, timeline_document.h) and is
// fed the engine's transport by ShellModel's one tick (ADR-0006: one 60 Hz
// pull timer, no second clock). The playhead reaches the timeline as a C++
// call and a scheduled redraw, never a signal; the counters are text and
// are re-published at most at the shell's state rate.
#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <array>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "autosave_stamp.h"
#include "edit_controller.h"
#include "engine_adapter.h"
#include "group_modifier.h"
#include "half_speed_play.h"
#include "peak_source.h"
#include "preferences.h"
#include "session_files.h"
#include "sonora/model/sequence_file.h"
#include <memory>
#include "import_model.h"
#include "foreign_import_model.h"
#include "session_import_adapters.h"
#include "time_format.h"
#include "marker_views.h"
#include "window_layouts.h"
#include "timeline_document.h"
#include "timeline_scene.h"

namespace sonora {
class CommandRegistry;
struct CommandContext;
}

namespace sonora::ui {

class FineWaveCache;

class SceneItem;
class TrackViewStore;
class WarpController;

class SessionModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString window READ window NOTIFY windowChanged)
    Q_PROPERTY(QString sessionName READ sessionName NOTIFY sessionChanged)
    Q_PROPERTY(bool synthetic READ synthetic NOTIFY sessionChanged)
    Q_PROPERTY(bool dirty READ dirty NOTIFY sessionChanged)
    Q_PROPERTY(QString sessionFile READ sessionFile NOTIFY sessionChanged)
    Q_PROPERTY(int trackCount READ trackCount NOTIFY contentChanged)
    Q_PROPERTY(QStringList trackNames READ trackNames NOTIFY contentChanged)
    // Each track's palette colour (Theme.paletteColour), stored on the track
    // so it moves with it (ADR-0023, update of 2026-11-02).
    Q_PROPERTY(QList<int> trackColours READ trackColours NOTIFY contentChanged)
    Q_PROPERTY(QVariantList groupList READ groupList NOTIFY contentChanged)
    // One entry per track: the groups it is in, {group, name, colour, active},
    // in group order (ADR-0287: a track may be in several).
    Q_PROPERTY(QVariantList trackGroupTags READ trackGroupTags NOTIFY contentChanged)
    // Some track is in a group: the Mix strips reserve the chip row together.
    Q_PROPERTY(bool anyGroupTagged READ anyGroupTagged NOTIFY contentChanged)
    Q_PROPERTY(QList<int> hiddenBuses READ hiddenBuses NOTIFY hiddenStripsChanged)
    Q_PROPERTY(QList<int> hiddenVcas READ hiddenVcas NOTIFY hiddenStripsChanged)
    // Each track's active playlist, by row: what its selector shows.
    Q_PROPERTY(QStringList playlistNames READ playlistNames NOTIFY contentChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY contentChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY contentChanged)
    // The Edit menu's first two items, as Pro Tools words them: "Undo
    // Paste", "Redo Trim"; "Can't Undo" when there is nothing to undo.
    Q_PROPERTY(QString undoText READ undoText NOTIFY contentChanged)
    Q_PROPERTY(QString redoText READ redoText NOTIFY contentChanged)
    // Pro Tools' Undo History window: [{label, done}] for every step after
    // the floor, oldest first; `done` false for the steps redo would bring
    // back, which the window shows in italics.
    Q_PROPERTY(QVariantList undoHistory READ undoHistory NOTIFY contentChanged)
    // Older steps were dropped as the history filled (the floor is an edit,
    // not the session as it was opened): undo cannot reach back to the start.
    // Where the document is in undoHistory: the number of done rows.
    Q_PROPERTY(int undoHistoryDepth READ undoHistoryDepth NOTIFY contentChanged)
    Q_PROPERTY(bool undoHistoryTrimmed READ undoHistoryTrimmed NOTIFY contentChanged)
    Q_PROPERTY(bool undoHistoryOpen READ undoHistoryOpen NOTIFY undoHistoryOpenChanged)
    // Pro Tools' Memory Locations window: [{id, number, name, start, end,
    // length, range}] for every marker, in time order, the times in the main
    // counter's format; `range` true for a selection marker.
    Q_PROPERTY(QVariantList markers READ markers NOTIFY markersChanged)
    // Sections (range markers) with Move to / Copy to, ADR-0116: [{row, name,
    // start, length}], the destination (the insertion point, in the main
    // counter's format) and the last refusal or what the edit left, held.
    Q_PROPERTY(QVariantList arrangementSections READ arrangementSections NOTIFY markersChanged)
    Q_PROPERTY(QString arrangementDestination READ arrangementDestination NOTIFY selectionChanged)
    Q_PROPERTY(QString arrangementNotice READ arrangementNotice NOTIFY arrangementNoticeChanged)
    Q_PROPERTY(bool memoryLocationsOpen READ memoryLocationsOpen NOTIFY memoryLocationsOpenChanged)
    // Setup > Latency (ADR-0019, update of 2026-10-26): window.latency.
    // The Event List window: the points of one automation lane of the
    // selected track, in time order (Logic's Event List, Pro Tools' lane
    // breakpoints), each editable by value and time.
    // The Edit window's Groups list, open or folded to its rail; window.groups_list flips it.
    Q_PROPERTY(bool groupsListOpen READ groupsListOpen WRITE setGroupsListOpen NOTIFY groupsListOpenChanged)
    Q_PROPERTY(bool eventListOpen READ eventListOpen NOTIFY eventListOpenChanged)
    Q_PROPERTY(QVariantList eventList READ eventList NOTIFY eventListChanged)
    Q_PROPERTY(QString eventListTitle READ eventListTitle NOTIFY eventListChanged)
    Q_PROPERTY(int eventLane READ eventLane NOTIFY eventListChanged)
    Q_PROPERTY(bool latencyOpen READ latencyOpen NOTIFY latencyOpenChanged)
    // File > Bounce Mix: the Bounce window (ui.mixer.bounce).
    Q_PROPERTY(bool bounceOpen READ bounceOpen NOTIFY bounceOpenChanged)
    // The source window.bounce asked the window to open on ("tracks", from the
    // Track menu), or empty. Emitted at every such request, also when the
    // window is already open and only has to change its source.
    Q_PROPERTY(QString bounceStartSource READ bounceStartSource NOTIFY bounceStartSourceChanged)
    Q_PROPERTY(bool stepSequencerOpen READ stepSequencerOpen NOTIFY stepSequencerOpenChanged)
    // Edit > Loops (window.loops, ADR-0163): the loop browser.
    Q_PROPERTY(bool loopsOpen READ loopsOpen NOTIFY loopsOpenChanged)
    // Setup > Preferences: window.preferences, what the operator starts with
    // (counter format, grid, edit mode) and why a save or a read was refused.
    Q_PROPERTY(bool preferencesOpen READ preferencesOpen NOTIFY preferencesChanged)
    Q_PROPERTY(QString prefCounter READ prefCounter NOTIFY preferencesChanged)
    Q_PROPERTY(QString prefGrid READ prefGrid NOTIFY preferencesChanged)
    Q_PROPERTY(QString prefMode READ prefMode NOTIFY preferencesChanged)
    Q_PROPERTY(QString prefNudge READ prefNudge NOTIFY preferencesChanged)
    Q_PROPERTY(QString prefZoomAnchor READ prefZoomAnchor NOTIFY preferencesChanged)
    Q_PROPERTY(bool prefClick READ prefClick NOTIFY preferencesChanged)
    Q_PROPERTY(QString prefLoopFolder READ prefLoopFolder NOTIFY preferencesChanged)
    Q_PROPERTY(bool prefCountOff READ prefCountOff NOTIFY preferencesChanged)
    Q_PROPERTY(bool prefReopenLast READ prefReopenLast NOTIFY preferencesChanged)
    Q_PROPERTY(bool prefRestoreAutosave READ prefRestoreAutosave NOTIFY preferencesChanged)
    // "Restored from autosave HH:MM" while the session shown is the engine's
    // autosave, not the saved file (ADR-0303); empty otherwise.
    Q_PROPERTY(QString restoredText READ restoredText NOTIFY restoredChanged)
    // The quiet "saved HH:MM" of the status bar (AutosaveStamp::text).
    Q_PROPERTY(QObject* autosaveStamp READ autosaveStamp CONSTANT)
    Q_PROPERTY(QString prefRefusal READ prefRefusal NOTIFY preferencesChanged)
    Q_PROPERTY(QString preferencesFile READ preferencesFile NOTIFY preferencesChanged)
    // Window configurations: the nine slots, {slot, stored, summary}, and
    // the list that shows them (window.configurations).
    Q_PROPERTY(QVariantList windowConfigs READ windowConfigs NOTIFY windowConfigsChanged)
    Q_PROPERTY(bool windowConfigsOpen READ windowConfigsOpen NOTIFY windowConfigsOpenChanged)
    // The tempo track under the Tempo and Meter rulers (tempo.track).
    // The marked point and a moved clip's lines, for TimelineGuides.qml:
    // {markOn, markX, startOn, startX, startText, heldOn, heldX, caughtStart,
    // caughtHeld}, x in timeline pixels (session_model_guides.cpp).
    Q_PROPERTY(QVariantMap guides READ guides NOTIFY guidesChanged)
    // The clip gain line on every clip (view.clip_gain_line).
    Q_PROPERTY(bool clipGainLine READ clipGainLine NOTIFY clipGainLineChanged)
    Q_PROPERTY(bool tempoTrackShown READ tempoTrackShown NOTIFY tempoTrackChanged)
    Q_PROPERTY(bool canPaste READ canPaste NOTIFY editStateChanged)
    Q_PROPERTY(QString editMode READ editMode NOTIFY editStateChanged)
    Q_PROPERTY(bool snapOn READ snapOn NOTIFY editStateChanged)
    Q_PROPERTY(bool automationFollowsEdit READ automationFollowsEdit NOTIFY editStateChanged)
    Q_PROPERTY(QString tool READ tool NOTIFY editStateChanged)
    // The Trim and Grabber sub-modes (ADR-0376): Standard/Stretch/Loop and Time/Separate/Object.
    Q_PROPERTY(QString trimMode READ trimMode NOTIFY editStateChanged)
    Q_PROPERTY(QString grabMode READ grabMode NOTIFY editStateChanged)
    Q_PROPERTY(QString gridValue READ gridValue NOTIFY editStateChanged)
    Q_PROPERTY(QString nudgeValue READ nudgeValue NOTIFY editStateChanged)
    Q_PROPERTY(QString fadeShape READ fadeShape NOTIFY editStateChanged)
    Q_PROPERTY(QString crossfadeShape READ crossfadeShape NOTIFY editStateChanged)
    Q_PROPERTY(int selectedTrack READ selectedTrack NOTIFY selectionChanged)
    // Track > Unfreeze is offered on a frozen track (ADR-0051); `renderWhat`
    // is what the render under way is doing, for the footer.
    Q_PROPERTY(bool selectedTrackFrozen READ selectedTrackFrozen NOTIFY editStateChanged)
    Q_PROPERTY(QString renderWhat READ renderWhat NOTIFY renderWhatChanged)
    // Track > Combine to Stereo / Split to Mono (ADR-0279): "combine" when
    // exactly two mono audio tracks are selected, "split" for one stereo audio
    // track, "" otherwise.
    Q_PROPERTY(QString stereoFold READ stereoFold NOTIFY editStateChanged)
    // Track > Process Selection With (ADR-0087) needs a range on the track.
    Q_PROPERTY(bool rangeOnSelectedTrack READ rangeOnSelectedTrack NOTIFY selectionChanged)
    // Every track the selection covers: the headers the Shift-click on R and I
    // acts on, drawn as selected.
    Q_PROPERTY(QList<int> selectedTracks READ selectedTracks NOTIFY selectionChanged)
    Q_PROPERTY(QString selectionStart READ selectionStart NOTIFY selectionChanged)
    Q_PROPERTY(QString selectionEnd READ selectionEnd NOTIFY selectionChanged)
    Q_PROPERTY(QString selectionLength READ selectionLength NOTIFY selectionChanged)
    Q_PROPERTY(qreal scrollY READ scrollY NOTIFY viewChanged)
    // The Edit timeline's horizontal view, in frames, for the scroll bar
    // (ADR-0300): it follows zoom because it is not in pixels.
    Q_PROPERTY(qreal viewStartFrames READ viewStartFrames NOTIFY hscrollChanged)
    Q_PROPERTY(qreal viewSpanFrames READ viewSpanFrames NOTIFY hscrollChanged)
    Q_PROPERTY(qreal viewContentFrames READ viewContentFrames NOTIFY hscrollChanged)
    Q_PROPERTY(qreal trackHeight READ trackHeight NOTIFY viewChanged)
    Q_PROPERTY(QString zoomText READ zoomText NOTIFY viewChanged)
    // ADR-0096: the timeline shows samples (the Pencil draws on them, the
    // Sample Edit panel shows), and a range lies inside one clip so a
    // sample.* command has something to change. The second also follows the
    // clips under the range: EditWindow.qml reads trackRows beside it.
    Q_PROPERTY(bool sampleView READ sampleView NOTIFY viewChanged)
    Q_PROPERTY(bool sampleEditable READ sampleEditable NOTIFY selectionChanged)
    // One entry per track: {top, shown, captions}. `top` is the row's top in
    // the track area before the scroll; `shown` says its automation lanes
    // are disclosed under it (ADR-0027), `captions` what each lane says about
    // itself (kLaneCount strings). The rows are not all `trackHeight` tall
    // once a lane is open, so the headers place themselves by `top`.
    Q_PROPERTY(QVariantList trackRows READ trackRows NOTIFY rowsChanged)
    Q_PROPERTY(qreal autolaneHeight READ autolaneHeight NOTIFY viewChanged)
    Q_PROPERTY(qreal compLaneHeight READ compLaneHeight NOTIFY viewChanged)
    Q_PROPERTY(bool quickSwipe READ quickSwipe NOTIFY editStateChanged)
    Q_PROPERTY(QVariantMap laneSelection READ laneSelection NOTIFY selectionChanged)
    // The lanes a disclosed track shows, top to bottom (kLaneCount names).
    Q_PROPERTY(QStringList autolaneNames READ autolaneNames CONSTANT)
    Q_PROPERTY(QList<bool> mutes READ mutes NOTIFY mixChanged)
    Q_PROPERTY(QList<bool> solos READ solos NOTIFY mixChanged)
    Q_PROPERTY(QList<bool> soloSafes READ soloSafes NOTIFY mixChanged)
    // Each strip's automation mode by name (Off, Read, Touch, Latch, Write, Trim).
    Q_PROPERTY(QStringList automationModes READ automationModes NOTIFY mixChanged)
    // Per strip, whether the track is in Input mode (Pro Tools' TrackInput,
    // the "I" button); Auto and Off are not.
    Q_PROPERTY(QList<bool> inputMonitors READ inputMonitors NOTIFY mixChanged)
    Q_PROPERTY(QList<bool> trackPunches READ trackPunches NOTIFY mixChanged)
    Q_PROPERTY(QList<bool> recordSafes READ recordSafes NOTIFY mixChanged)
    Q_PROPERTY(QList<bool> implicitMutes READ implicitMutes NOTIFY mixChanged)
    // Tracks a soloed bus makes audible, ADR-0024 section 4; the aux strips' are
    // SendModel::auxes()[i].implicitSolo.
    Q_PROPERTY(QList<bool> implicitSolos READ implicitSolos NOTIFY mixChanged)
    Q_PROPERTY(QList<qreal> gains READ gains NOTIFY mixChanged)
    Q_PROPERTY(QList<qreal> pans READ pans NOTIFY mixChanged)
    Q_PROPERTY(qreal busGain READ busGain NOTIFY mixChanged)
    Q_PROPERTY(bool anySolo READ anySolo NOTIFY mixChanged)
    Q_PROPERTY(QString mainCounter READ mainCounter NOTIFY counterChanged)
    Q_PROPERTY(QString mainCounterFormat READ mainCounterFormat NOTIFY counterChanged)
    Q_PROPERTY(QString subCounter READ subCounter NOTIFY counterChanged)
    Q_PROPERTY(QString subCounterFormat READ subCounterFormat NOTIFY counterChanged)
    // What the main counter takes typed, in its format.
    Q_PROPERTY(QString counterEntryHint READ counterEntryHint NOTIFY counterChanged)
    Q_PROPERTY(bool loopOn READ loopOn NOTIFY contentChanged)
    Q_PROPERTY(bool loopRecordOn READ loopRecordOn NOTIFY contentChanged)
    Q_PROPERTY(bool punchOn READ punchOn NOTIFY contentChanged)
    Q_PROPERTY(QString tempoText READ tempoText NOTIFY sessionChanged)
    // What the loader changed so that the open session's file still opened
    // (model::Repair): [{path, was, now, why}], one notice each, held until
    // the operator dismisses it or opens another session. A status line
    // would elide them and clear them in seconds; a value changed under
    // the operator must not be said only that briefly.
    Q_PROPERTY(QVariantList repairs READ repairs NOTIFY repairsChanged)
    // Why the last track delete, duplicate, move or new was refused while a
    // take ran (ADR-0023 §5): held until dismissed or until a track command
    // goes through, since the operator may be watching the take, not the
    // status line.
    Q_PROPERTY(QString trackRefusal READ trackRefusal NOTIFY trackRefusalChanged)
    Q_PROPERTY(bool copyWithAudio READ copyWithAudio WRITE setCopyWithAudio NOTIFY copyWithAudioChanged)
    Q_PROPERTY(bool templateMarkers READ templateMarkers WRITE setTemplateMarkers NOTIFY templateMarkersChanged)

public:
    // `synthetic_peaks`: the waveforms `peaks` draws are not the sources'
    // audio, and the window must say so whenever there is a region to draw.
    // The import worker uses the adapters below: stop it before they go.
    ~SessionModel() override {
        delete session_import_;
        session_import_ = nullptr;
        delete foreign_import_;
        foreign_import_ = nullptr;
    }
    SessionModel(TimelineDocument& doc, const PeakSource& peaks, bool synthetic_peaks,
                 QObject* parent = nullptr);

    // Where File > Save puts a new session and File > Open looks
    // (session_files.h). Set before the first save.
    void setSessionsDir(const QString& dir) { sessions_dir_ = dir; }
    // False under --kiosk: no portal there, so file choosers are our own.
    void setNativeFileDialogAllowed(bool on) { native_file_dialog_allowed_ = on; }
    // The engine's record folder (ADR-0204 amendment of 2026-11-15), held:
    // new sessions are made and saved there, so File > Open and the unsaved
    // recordings look there as well as in the sessions folder.
    void setRecordFolder(const QString& dir) { record_folder_ = dir; }
    // What the engine says about its tracks, for refusing a track command
    // here before it is sent (ADR-0023 §5): which are armed, by row, and the
    // engine's track capacity, not its inputs (0: no limit known, no engine).
    void setEngineTracks(std::function<std::vector<bool>()> armed, std::function<int()> count) {
        engine_armed_ = std::move(armed);
        engine_track_count_ = std::move(count);
    }
    // The capture channels of the audio device in use, 0 when the engine has
    // not said (ADR-0248): the New Tracks dialog's input rule and its
    // "One mono track per input" action need it, and hide that action without it.
    void setCaptureChannels(std::function<int()> capture) { capture_channels_ = std::move(capture); }
    // The connected device's outputs, for the New Tracks Out column (ADR-0273).
    void setDevice(std::function<DeviceOutputs()> dev) { device_ = std::move(dev); }
    Q_INVOKABLE int captureChannels() const { return capture_channels_ ? capture_channels_() : 0; }
    // Capture inputs of that device no audio track uses.
    // Why track.new would refuse these rows, empty when they are fine: the
    // dialog shows it held, beside the rows, before anything is sent.
    Q_INVOKABLE QString newTracksProblem(const QString& spec) const;
    // The dialog's input column: per row, the capture input its first track
    // would take; and the outputs a track can feed, as {label, token}.
    Q_INVOKABLE QStringList newTracksInputs(const QString& spec) const;
    Q_INVOKABLE QVariantList newTracksOutputs();
    Q_INVOKABLE int freeInputCount() const { return ctl_.free_input_count(captureChannels()); }
    // After a device is picked (ADR-0274): the number of mono tracks the new
    // device could carry beyond the session's, held until dismissed, a
    // session opens or the tracks are made. 0: nothing is offered.
    Q_PROPERTY(int inputOffer READ inputOffer NOTIFY inputOfferChanged)
    int inputOffer() const { return input_offer_; }
    Q_INVOKABLE void offerInputs();
    Q_INVOKABLE void dismissInputOffer();
    // Why the last output change was refused (ADR-0024): a loop through the
    // buses, held until dismissed or until a routing change goes through,
    // as the track refusal is, since the status line clears in seconds.
    Q_PROPERTY(QString routingRefusal READ routingRefusal NOTIFY routingRefusalChanged)
    QString routingRefusal() const { return routing_refusal_; }
    Q_INVOKABLE void dismissRoutingRefusal() { setRoutingRefusal(QString()); }
    // An output change's outcome: held when refused, cleared when it went through.
    bool reportRouting(bool ok, const std::string& why) {
        setRoutingRefusal(ok ? QString() : QString::fromStdString(why));
        return run(ok, std::string());
    }
    QString trackRefusal() const { return track_refusal_; }
    Q_INVOKABLE void dismissTrackRefusal() { setTrackRefusal(QString()); }
    const QString& sessionsDir() const { return sessions_dir_; }
    // The engine's SessionFolder (ADR-0018 §4): where it writes this
    // session's takes. A first Save goes there while the folder holds no
    // session file, as <folder>/<folder's name>.sonora, so the session file
    // is beside its audio. Empty, or a folder another session's file is
    // in: the sessions folder above, as before the engine said.
    // `untitled` (kFolderUntitled, ADR-0018 §3): the engine made the folder
    // for a new session, and renames it at the first Save. A session the
    // operator named is then saved as <folder's parent>/<name>/<name>.sonora,
    // which the engine renames the folder to, so it keeps its name; one
    // without a name of its own is saved in the folder, under its name.
    void setEngineFolder(const QString& folder, bool untitled = false) {
        // Qt's own form, '/', whatever separator the engine reported.
        const QString now = QDir::fromNativeSeparators(folder);
        const bool moved = now != engine_folder_;
        engine_folder_ = now;
        engine_untitled_ = untitled;
        if (moved) emit engineFolderChanged();
    }
    const QString& engineFolder() const { return engine_folder_; }
    // Where Save as Template writes and New from Template lists
    // (session_files.h default_templates_dir(), ADR-0030 §4).
    void setTemplatesDir(const QString& dir) { templates_dir_ = dir; }
    const QString& templatesDir() const { return templates_dir_; }

    // File > Save: to the file the session came from, or, the first time, to
    // a new folder named after the session ("Untitled" when it has no
    // name). A save with nothing changed since the last one writes nothing.
    // The engine writes the folder (TimelineDocument::save_session, ADR-0015
    // update of 2026-10-25): the bytes are serialised here and the file is
    // named here, and the save is done when the engine answers, which while
    // a take is open is after its next checkpoint.
    //
    // A session with inserts is first brought up to date with its running
    // plugins (TimelineDocument::flush_plugin_state, ADR-0012 §8): the file
    // is written only once the engine has answered, so it holds the values
    // moved in a plugin's own editor and the state each plugin has now.
    // Until then the save is waiting, and says so; a flush that could not
    // have every plugin's state still saves, and the notice names what is
    // not current.
    bool saveSession(std::string& why);
    // File > Save As (`copy` false) and File > Save Copy In (`copy` true):
    // a new session folder `name` beside the engine's folder (the sessions
    // folder when there is none), made by the engine from the session's
    // media (ModelAction::SaveAs, ADR-0018 §5), after the plugins' state is
    // collected as for Save. Save As goes on in the new session under its
    // name: the window names the new file once the engine's SessionFolder
    // says it moved there. Save Copy In leaves the session as it is, with
    // the audio when copyWithAudio(). Refused for a name that cannot name a
    // folder or names one that exists, while a take is open, and while a
    // save is in hand. A failure the engine reports later is a held notice.
    bool saveSessionAs(const QString& name, bool copy, std::string& why);
    // File > Save as Template (ADR-0030 §3): model::template_of() of the
    // session, markers only with `markers`, written by the engine as a Save
    // Copy In without the audio to <templates>/<name>/<name>.sonora, with
    // the plugin states it names, after the plugins' state is collected as
    // for Save. The session stays as it is. Refused as Save Copy In is, and
    // for a template name in use.
    bool saveSessionAsTemplate(const QString& name, bool markers, std::string& why);
    // New from Template (ADR-0030 §3): the template file read as a session
    // file is, made a new session `name` (model::session_from_template(), a
    // fresh id), loaded with the template's path so the plugins start from
    // its states, and, once the engine has taken the Load, saved as
    // <sessions>/<name>/<name>.sonora, where the session goes on. Refused
    // while a take is open or a save is in hand, over unsaved edits unless
    // `discard`, for a name in use in the sessions folder, and for a
    // template at another sample rate. A Save As the engine refuses later
    // is a held notice; the session is then open unsaved, and its first
    // save goes to the sessions folder, never beside the template.
    bool newSessionFromTemplate(const QString& file, const QString& name, bool discard,
                                std::string& why);
    // Why an Engine command must not be sent now, or empty (KeyRouter's
    // refusal, ADR-0030 §3): Record and Record Ready while the engine is, or
    // is about to be, in a template's folder, so no take ever lands there.
    std::string commandRefusal(const std::string& command) const;
    // Save Copy In's "All audio files", kept between copies as Pro Tools does.
    bool copyWithAudio() const { return copy_with_audio_; }
    void setCopyWithAudio(bool on) {
        if (on == copy_with_audio_) return;
        copy_with_audio_ = on;
        emit copyWithAudioChanged();
    }
    // Save as Template's "Markers" (ADR-0030 §2: off unless asked), kept
    // between templates as copyWithAudio is between copies.
    bool templateMarkers() const { return template_markers_; }
    void setTemplateMarkers(bool on) {
        if (on == template_markers_) return;
        template_markers_ = on;
        emit templateMarkersChanged();
    }
    // The template browser's Rename and Delete (ADR-0030 §4): the folder
    // <templates>/<from> and its session file renamed to <to>, or the folder
    // removed. The interface does it, as no engine action names a template;
    // so it is refused while the engine is in that template's folder (its
    // autosave goes there), while a save or a New from Template is in hand,
    // for a name that is not a listed template, and for a name in use.
    bool renameSessionTemplate(const QString& from, const QString& to, std::string& why);
    bool deleteSessionTemplate(const QString& name, std::string& why);
    // Waiting for the plugins' state, or for the engine to write the file.
    bool saveWaiting() const { return save_waiting_ || save_writing_; }
    // How long a save waits for the engine's FlushPluginState reply before
    // the operator is told, and a second Save may write without it. The
    // engine bounds each GetState itself (ADR-0012 §8) and answers well
    // inside this; past it the engine is wedged, and the session matters
    // more than one plugin's latest state. The same patience bounds the
    // wait for the engine's answer to the Save itself, after which a second
    // Save asks again. Tests shorten it.
    void setFlushPatienceMs(qint64 ms) { flush_patience_ms_ = ms; }
    // File > Open. Refused while a take is open, at another sample rate
    // than this session's, and over unsaved changes unless `discard`. A
    // file the loader repaired opens modified: what is shown is not what
    // the file holds, and the next save writes the current format knowingly.
    // `restore`: the engine opens the file as of a newer autosave of it, if
    // it has one (ADR-0303); the session then reads as modified, with the
    // line to Revert to saved.
    bool openSessionFile(const QString& file, bool discard, std::string& why, bool restore = false);
    // Whether the engine is a fresh one (an Untitled session nobody has
    // touched): the only one a launch may open the last session into.
    bool engineIsFresh() const;
    // The engine's autosave is what is shown; 0 when the saved file is.
    uint64_t restoredAt() const { return restored_at_; }
    QString restoredText() const;
    QObject* autosaveStamp() { return stamp_; }
    // "Revert to saved": the engine loads the file again and sets the
    // autosave aside; held notice if it refuses.
    Q_INVOKABLE void revertToSaved();
    // The File > Open just made never reached the engine (its connection was
    // lost first). What is shown is the engine's document, not that file's,
    // so the window stops naming the file and Save never writes over it.
    void openWasLost();
    // The engine refused the File > Open just made, and kept its session,
    // which is shown again. The window names that session's file again,
    // with its saved bytes and repairs, so Save writes it and never the
    // refused file, and the engine's cleanup never runs in the refused
    // file's folder. `later_load`: another Open is in flight and shown, so
    // the window keeps naming it, and that one's refusal can only clear.
    void openWasRefused(const QString& why, bool later_load);
    // The file shown before the last Open, empty when there was none or it
    // was never saved: what Stop on the missing-interface dialog goes back to.
    QString fileBeforeOpen() const { return before_open_.valid ? before_open_.file : QString(); }

    // The interface's editing commands, installed before KeyRouter::prepare().
    void installCommands(CommandRegistry& local);
    // The track a target-less track command acts on: the selection.
    int selectedTrackForCommands() const { return ctl_.lead_track(); }

    // An edit made beside the Edit controller (an insert slot) went to the
    // document: re-publish what changed, and say `why` when it was refused.
    bool reportEdit(bool ok, const std::string& why) { return run(ok, why); }

    // From ShellModel's tick, on the GUI thread, every tick.
    void onTransport(const TransportSnapshot& t, bool alive);
    // From ShellModel's tick after onTransport (ShellModel::LiveTakeSink):
    // the take being recorded, drawn growing on each armed track's lane.
    void onLiveTake(const EngineFrame& f, const std::vector<float>& peaks, bool alive);
    const LiveTake& liveTake() const { return live_; }
    // The document changed under the windows: the engine's update, another
    // interface's edit, or a refused edit taken back (ReplicaDocument).
    void documentUpdated();

    void attachItem(SceneItem* item);
    void detachItem(SceneItem* item);

    EditController& controller() { return ctl_; }
    // After a change to the document made outside a command (a loop placed by
    // the Loops panel's import): publish what changed.
    void resync() { sync(); }
    const PeakSource& peaks() const { return peaks_; }
    const TransportOverlay& transportOverlay() const { return overlay_; }

    QString window() const { return window_; }
    QString sessionName() const;
    bool synthetic() const;
    bool dirty() const { return doc_.revision() != saved_revision_; }
    QString sessionFile() const { return file_; }
    int trackCount() const;
    QStringList trackNames() const;
    QList<int> trackColours() const;
    QStringList playlistNames() const;
    QVariantList trackRows() const;
    qreal autolaneHeight() const { return ctl_.view().autolane_height; }
    qreal compLaneHeight() const { return ctl_.view().comp_lane_height; }
    bool quickSwipe() const { return ctl_.quick_swipe(); }
    // The range selected on a take lane: {track, lane (its index in the
    // track's laneNames), ready}, for the lane's Copy to Main button.
    QVariantMap laneSelection() const;
    QStringList autolaneNames() const;
    // Whether the lane has breakpoints: the lane header's Clear button is
    // dimmed without them. Re-read when rowsChanged.
    Q_INVOKABLE bool autolaneHasPoints(int track, int lane) const {
        return ctl_.lane_has_points(track, lane);
    }
    // The track's playlists in their order, for its selector's menu.
    Q_INVOKABLE QStringList trackPlaylists(int track) const;
    // Channels of the track: two or more makes its pan a balance.
    Q_INVOKABLE int trackChannels(int track) const;
    bool canUndo() const { return doc_.can_undo(); }
    bool canRedo() const { return doc_.can_redo(); }
    QString undoText() const;
    QString redoText() const;
    QVariantList undoHistory() const;
    int undoHistoryDepth() const { return static_cast<int>(doc_.history().undo_depth()); }
    bool undoHistoryTrimmed() const;
    bool undoHistoryOpen() const { return undo_history_open_; }
    void setUndoHistoryOpen(bool on);
    // A click on row `row` of undoHistory, as in Pro Tools: on a done step it
    // undoes that step and every later one; on an undone step it redoes up
    // to and including it.
    Q_INVOKABLE bool undoHistoryClick(int row);
    // Undo All and Redo All, from the window's buttons.
    Q_INVOKABLE bool undoHistoryAll(bool undo);
    QVariantList markers() const;
    bool memoryLocationsOpen() const { return memory_locations_open_; }
    void setMemoryLocationsOpen(bool on);
    bool groupsListOpen() const { return groups_list_open_; }
    void setGroupsListOpen(bool on);
    bool eventListOpen() const { return event_list_open_; }
    void setEventListOpen(bool on);
    QVariantList eventList() const;
    QString eventListTitle() const;
    int eventLane() const { return ctl_.event_lane(); }
    // The lane the list shows: 0 Volume, 1 Pan, 2 Volume Trim.
    Q_INVOKABLE void setEventLane(int lane);
    // Row `row` given the value and time typed in the window: the value as the
    // lane says it ("-6.0", "<30" for a pan), the time in the main counter's
    // format. Either may be empty to keep what the row has. One undo step.
    Q_INVOKABLE bool eventEdit(int row, const QString& time, const QString& value);
    Q_INVOKABLE bool eventDelete(int row);
    bool latencyOpen() const { return latency_open_; }
    QVariantMap guides() const;
    bool clipGainLine() const { return ctl_.view().gain_lines; }
    void setClipGainLine(bool on);
    bool tempoTrackShown() const { return tempo_track_; }
    bool bounceOpen() const { return bounce_open_; }
    QString bounceStartSource() const { return bounce_start_source_; }
    Q_INVOKABLE void setBounceOpen(bool on);
    bool stepSequencerOpen() const { return step_sequencer_open_; }
    void setStepSequencerOpen(bool on);
    bool loopsOpen() const { return loops_open_; }
    // Edit > Sync Tracks (edit.sync_tracks, ADR-0353): main wires the window and says so, so
    // the command refuses by name where there is none instead of doing nothing.
    void setSyncTracksAvailable(bool on) { sync_tracks_available_ = on; }
    // File > Drum Kits (window.drum_kits, ADR-0400).
    void setDrumKitsAvailable(bool on) { drum_kits_available_ = on; }
    void setLoopsOpen(bool on);
    bool preferencesOpen() const { return prefs_open_; }
    QString prefCounter() const { return QString::fromLatin1(time_format_name(prefs_.counter)); }
    QString prefGrid() const { return QString::fromLatin1(grid_value_name(prefs_.grid)); }
    QString prefMode() const { return QString::fromLatin1(edit_mode_name(prefs_.mode)); }
    QString prefZoomAnchor() const { return QString::fromLatin1(zoom_anchor_name(prefs_.zoom_anchor)); }
    QString prefNudge() const { return QString::fromLatin1(nudge_value_name(prefs_.nudge)); }
    bool prefClick() const { return prefs_.click_at_start; }
    bool prefCountOff() const { return prefs_.count_off_at_start; }
    bool prefReopenLast() const { return prefs_.reopen_last; }
    bool prefRestoreAutosave() const { return prefs_.restore_autosave; }
    QString prefLoopFolder() const { return QString::fromStdString(prefs_.loop_folder); }
    QString prefRefusal() const { return prefs_refusal_; }
    QString preferencesFile() const { return prefs_file_; }
    Q_INVOKABLE void setPreferencesOpen(bool on);
    // The file the preferences live in; read now and applied. A file that
    // cannot be read leaves the defaults and holds the reason in the window.
    void setPreferencesFile(const QString& file);
    // One choice: `what` is "counter", "grid" or "mode", `value` a name from
    // the window's lists. It applies at once and is saved; a name that is not
    // in the list, or a save that fails, is held in the window.
    Q_INVOKABLE bool setPreference(const QString& what, const QString& value);
    Q_INVOKABLE void setLatencyOpen(bool on);

    // --- window configurations (window.config_store, window.config_recall) ---
    QVariantList windowConfigs() const;
    bool windowConfigsOpen() const { return window_configs_open_; }
    Q_INVOKABLE void setWindowConfigsOpen(bool on);
    // A floating window reports where it is (on load, and as it is dragged),
    // so a configuration stores what is on screen. `id` is a
    // WindowLayouts::ids() entry.
    Q_INVOKABLE void windowPlaced(const QString& id, int x, int y);
    // {x, y} the window was last placed at, from a recalled configuration
    // or its own report; empty before either.
    Q_INVOKABLE QVariantMap windowPlace(const QString& id) const;
    // A window that is open outside this model (the Transport window keeps
    // its own flag) tells it, so a configuration stores it.
    void noteWindowOpen(const QString& id, bool open);
    // How a recalled configuration opens and closes the Transport window.
    void setTransportOpenHook(std::function<void(bool)> hook) { transport_open_hook_ = std::move(hook); }
    // Where the configurations are kept; loaded now. A file that cannot be
    // read is a held notice, and the slots start empty.
    void setLayoutsFile(const QString& path);
    bool storeWindowConfig(int slot, std::string& why);
    bool recallWindowConfig(int slot, std::string& why);
    const WindowLayouts& layouts() const { return layouts_; }
    // A row of `markers`: recalled (the selection moves to it), or cleared,
    // one undo step.
    Q_INVOKABLE bool recallMarker(int row);
    Q_INVOKABLE bool removeMarker(int row);
    // A Start or End typed in Memory Locations, in the main counter's format;
    // an empty End makes a point marker. The refusal, or "" when done.
    Q_INVOKABLE QString setMarkerTime(int row, bool end, const QString& text);
    // The marker ruler's context menu, by marker id (session_model_markers.cpp).
    Q_INVOKABLE void selectMarker(const QString& id);
    Q_INVOKABLE void deleteMarker(const QString& id);
    Q_INVOKABLE void setMarkerFromSelection(const QString& id, bool start, bool end);
    // The row of the picked marker (what Delete removes), -1 for none.
    Q_INVOKABLE int selectedMarkerRow() const;
    // The view a marker recalls (ADR-0137): captured from the Edit window
    // now, cleared, or its Zoom / Track layout toggle set. Kept per machine.
    Q_INVOKABLE bool storeMarkerView(int row);
    Q_INVOKABLE bool clearMarkerView(int row);
    Q_INVOKABLE bool setMarkerViewPart(int row, bool zoom, bool on);
    void setMarkerViewsFile(const QString& path);
    // Hides exactly these tracks on a recall that ticks Track layout.
    void setMarkerTrackHider(EditController::TrackHider hide);
    // Section `row` of arrangementSections moved or copied to the insertion point.
    Q_INVOKABLE bool arrangementApply(int row, bool move);
    QVariantList arrangementSections() const;
    QString arrangementDestination() const;
    QString arrangementNotice() const { return arrangement_notice_; }
    // A click on the Markers ruler: on a marker it recalls it, and with Alt
    // clears it, as Pro Tools' Option-click does; elsewhere it places the
    // insertion point, as the other rulers do.
    Q_INVOKABLE void markerRulerClick(qreal x, bool alt);
    // The marker under the pointer as {id, x, grip}, empty over none, and its
    // drop. `grip` is "move", "start" or "end"; `x` the dragged line's.
    Q_INVOKABLE QVariantMap markerAt(qreal x, qreal y = 0, qreal height = 0) const;
    Q_INVOKABLE void dropMarker(const QString& id, qreal x,
                                const QString& grip = QStringLiteral("move"));
    // The Qt::CursorShape for the lanes: what a press at the point would do.
    Q_INVOKABLE int cursorAt(qreal x, qreal y) const;
    bool canPaste() const { return !ctl_.clipboard().empty(); }
    QString editMode() const { return QString::fromLatin1(edit_mode_name(ctl_.mode())); }
    // Snap to Grid in Slip, Shuffle and Spot (edit.toggle_snap).
    bool snapOn() const { return ctl_.snap(); }
    bool automationFollowsEdit() const { return ctl_.automation_follows_edit(); }
    QString tool() const { return QString::fromLatin1(tool_name(ctl_.tool())); }
    QString trimMode() const { return QString::fromLatin1(trim_mode_name(ctl_.trim_mode())); }
    QString grabMode() const { return QString::fromLatin1(grab_mode_name(ctl_.grab_mode())); }
    QString nudgeValue() const { return QString::fromLatin1(ctl_.nudge_controller().label()); }
    QString gridValue() const { return QString::fromLatin1(grid_value_name(ctl_.grid())); }
    QString fadeShape() const { return QString::fromLatin1(fade_shape_name(ctl_.fade_shape())); }
    QString crossfadeShape() const {
        return QString::fromLatin1(fade_shape_name(ctl_.crossfade_shape()));
    }
    int selectedTrack() const { return ctl_.lead_track(); }
    QList<int> selectedTracks() const;
    QString selectionStart() const;
    QString selectionEnd() const;
    QString selectionLength() const;
    qreal scrollY() const { return ctl_.view().scroll_y; }
    qreal viewStartFrames() const { return ctl_.view().scroll; }
    qreal viewSpanFrames() const { return ctl_.view().width * ctl_.view().fpp; }
    qreal viewContentFrames() const;
    qreal trackHeight() const { return ctl_.view().track_height; }
    QString zoomText() const;
    bool sampleView() const { return ctl_.sample_zoom(); }
    bool sampleEditable() const {
        std::string argument, why;
        return ctl_.sample_edit_argument("repair", std::string(), argument, why);
    }
    QList<bool> mutes() const;
    QList<bool> solos() const;
    QList<bool> soloSafes() const;
    QStringList automationModes() const;
    QList<bool> inputMonitors() const;
    QList<bool> trackPunches() const;
    QList<bool> recordSafes() const;
    // Per strip, whether another track's solo silences it: some track is
    // soloed, this one is not, and it is not solo safe. The engine's rule
    // (Session::process()), so the Mix window's outline says what is heard.
    QList<bool> implicitMutes() const;
    QList<bool> implicitSolos() const;
    QList<qreal> gains() const;
    QList<qreal> pans() const;
    qreal busGain() const { return ctl_.snapshot().mix.bus.gain_db; }
    bool anySolo() const;
    QString mainCounter() const { return main_counter_; }
    QString mainCounterFormat() const { return QString::fromLatin1(time_format_name(main_fmt_)); }
    QString subCounter() const { return sub_counter_; }
    QString subCounterFormat() const { return QString::fromLatin1(time_format_name(sub_fmt_)); }
    QString counterEntryHint() const { return QString::fromLatin1(time_entry_hint(main_fmt_)); }
    bool loopOn() const;
    bool loopRecordOn() const;
    bool punchOn() const;
    QString tempoText() const;
    QVariantList repairs() const { return repairs_; }
    Q_INVOKABLE void dismissRepair(int index);

    // --- Edit window: track-area pixels ---
    Q_INVOKABLE void setViewport(qreal width, qreal height);
    // The same from inside a layout pass (the timeline being resized): the
    // view takes the size now, so whoever asks next gets it, and QML hears of
    // it one turn of the event loop later, once, after the layout is done.
    void viewportResized(qreal width, qreal height);
    Q_INVOKABLE void press(qreal x, qreal y);
    Q_INVOKABLE void drag(qreal x, qreal y);
    Q_INVOKABLE void release(qreal x, qreal y);
    // On a timer while the button is down (EditController::edge_scroll).
    Q_INVOKABLE void edgeScroll(qreal x, qreal y);
    // Pro Tools' double-click on a region with the Grabber (the Smart
    // Tool's lower half): the Name dialog for it, as region.rename asks.
    Q_INVOKABLE void doubleClick(qreal x, qreal y);
    // A wheel step: vertical scrolls the lanes, horizontal (or Shift)
    // scrolls time, Ctrl zooms about the pointer.
    Q_INVOKABLE void wheel(qreal x, qreal dx, qreal dy, bool shift, bool ctrl);
    Q_INVOKABLE void rulerClick(qreal x);
    // The scroll bar and the middle-button pan (ADR-0300). `scrollToFrame`
    // puts `frame` at the left edge (never before 0, no upper limit, as the
    // wheel has none); `panBy` moves the view by pixels like a wheel step.
    Q_INVOKABLE void scrollToFrame(qreal frame);
    Q_INVOKABLE void panBy(qreal dxPx, qreal dyPx);
    // Editing on the Tempo and Meter rulers (ADR-0140; ConductorRulerEdit.qml,
    // ui/conductor/qt). Each returns "" or the refusal, which the ruler shows
    // beside itself; each edit is one Undo Tempo step, refused during a take.
    // `mark` is a tempo-map index (-1: a new change at the insertion point).
    Q_INVOKABLE QString conductorDragEnd(int mark, qreal dy, bool wholeBpm);
    Q_INVOKABLE QString conductorTypeTempo(int mark, const QString& text);
    Q_INVOKABLE QString conductorRemove(int mark);
    Q_INVOKABLE QString conductorSetMeter(qreal x, int beats, int note);
    Q_INVOKABLE void selectTrack(int index);
    // --- track names and the Groups list (session_model_track_groups.cpp) ---
    // A click on a track's name: Shift extends, Ctrl toggles (Qt modifiers).
    Q_INVOKABLE void clickTrack(int index, int modifiers);
    // A name dragged and dropped before row `before`: the selected tracks
    // when `track` is one of them, else `track` alone. A refusal is held.
    Q_INVOKABLE bool dropTracks(int track, int before);
    // One {name, active, members (display indices), colour, kind, hidden}
    // per group; `kind` "Edit", "Mix" or "Edit/Mix".
    QVariantList groupList() const;
    // The New Group dialog's OK: the selected tracks; `kind` "edit", "mix"
    // or "both"; `attrs` from "volume", "mute", "solo", "record",
    // "selection"; `colour` -1 leaves the tracks' colours.
    Q_INVOKABLE bool createGroup(const QString& name, const QString& kind, const QStringList& attrs,
                                 int colour);
    Q_INVOKABLE bool setGroupActive(int group, bool active);
    Q_INVOKABLE bool renameGroup(int group, const QString& name);
    Q_INVOKABLE bool deleteGroup(int group);
    Q_INVOKABLE bool colourGroup(int group, int colour);
    Q_INVOKABLE bool selectGroup(int group);
    QVariantList trackGroupTags() const;
    bool anyGroupTagged() const;
    Q_INVOKABLE QVariantList groupsOfTrack(int track) const;
    // The Edit Group dialog's OK: `group`'s members become `members`
    // (indices) and its name `name` (empty keeps it), one undo step. Fewer
    // than two members is refused and held; the dialog offers Dissolve.
    Q_INVOKABLE bool editGroup(int group, const QString& name, const QList<int>& members);
    Q_INVOKABLE bool setGroupMembers(int group, const QList<int>& members);
    Q_INVOKABLE QList<int> groupMembers(int group) const;
    // --- aux buses in groups, and bus colours (bus indices) ---
    // As groupsOfTrack, for a bus.
    Q_INVOKABLE QVariantList groupsOfBus(int bus) const;
    // {bus, name, member} for every bus with a strip, against `group`.
    Q_INVOKABLE QVariantList busChoices(int group) const;
    Q_INVOKABLE bool setBusInGroup(int group, int bus, bool in);
    // -1 takes the colour off.
    Q_INVOKABLE bool setBusColour(int bus, int colour);
    // The Edit Group dialog's OK, tracks and buses together.
    Q_INVOKABLE bool editGroupStrips(int group, const QString& name, const QList<int>& tracks,
                                     const QList<int>& buses);
    // The aux buses and VCAs the Mix window does not draw, by index, from the
    // Strips menu or a group's eye. Interface state, kept per session id in
    // the machine's track views, never in the session (ADR-0130 amendment).
    QList<int> hiddenBuses() const;
    QList<int> hiddenVcas() const;
    Q_INVOKABLE void setBusesHidden(const QList<int>& buses, bool hidden);
    Q_INVOKABLE void setVcasHidden(const QList<int>& vcas, bool hidden);
    Q_INVOKABLE void showAllStrips();
    // Where they are kept; without one they last as long as this object.
    void setStripViews(TrackViewStore* store);
    // A new aux bus fed by the group: sends, or the members' outputs.
    Q_INVOKABLE bool routeGroup(int group, bool asReturn);
    // The tracks a Shift-click on a track's R or I button acts on (Pro
    // Tools' "apply to the selected tracks"): the selection's tracks when it
    // covers `track`, else `track` alone, so a click never changes tracks
    // away from the one the operator pointed at.
    Q_INVOKABLE QList<int> selectedTracksFor(int track) const;
    // A click on a track's I button. Alone it toggles the track; with Alt
    // every audio track takes the clicked track's new state, with Shift the
    // selected tracks do (MIDI and instrument tracks have no input and are
    // left as they are).
    Q_INVOKABLE void inputClick(int track, int modifiers);
    // The triangle on a track header: discloses or hides the track's
    // automation lanes. A refusal (a MIDI track) is a notice.
    Q_INVOKABLE void toggleAutolanes(int track);
    // The vertical scale of an automation lane (ADR-0364): the text on its
    // header's button, the menu's choice ("3" "6" "12" "24" "fit" "full",
    // "pan25" "pan50" "pan100"), and the lane under a timeline point as
    // [track, lane] (empty elsewhere), for the right-click menu.
    Q_INVOKABLE QString laneScaleText(int track, int lane) const;
    Q_INVOKABLE void setLaneSpan(int track, int lane, const QString& key);
    Q_INVOKABLE QVariantList laneAt(qreal x, qreal y) const;
    // The Edit window's region menu: [audio track, region id as a decimal
    // string] of the region under a timeline point; empty anywhere else and
    // during a drag. The region is selected unless the selection already
    // holds it, which is then kept. pickRegion selects one by id, false when
    // it is gone.
    Q_INVOKABLE QVariantList pickRegionAt(qreal x, qreal y);
    bool pickRegion(model::Id region);
    // Alt+wheel zooms and Shift+wheel moves the centre of the lane under the
    // pointer; false when it is not over one (the caller then scrolls).
    Q_INVOKABLE bool laneWheel(qreal x, qreal y, qreal dx, qreal dy, bool alt, bool shift);
    // Ctrl held during a gesture: breakpoint values are free, not snapped.
    // Alt copies a range dragged to another track, Shift holds its time
    // (ADR-0368).
    Q_INVOKABLE void setPointerModifiers(bool ctrl, bool alt = false, bool shift = false);
    Q_INVOKABLE void cycleGrid();
    Q_INVOKABLE void cycleNudge();
    // The toolbar's dropdowns: every value in the order the cycle visits
    // them, and a pick by name (an unknown name changes nothing).
    Q_INVOKABLE QStringList gridValues() const;
    Q_INVOKABLE QStringList nudgeValues() const;
    Q_INVOKABLE void setGridValue(const QString& name);
    Q_INVOKABLE void setNudgeValue(const QString& name);
    // A file peak source finished a source: redraw the lanes (GUI thread).
    void peaksReady();
    // The shape the next fade, or crossfade, is made with: the no-dialog
    // fades use the last shape chosen, as Pro Tools' do.
    Q_INVOKABLE void cycleFadeShape();
    Q_INVOKABLE void cycleCrossfadeShape();
    // The gain a fade shape ("linear", "equal_power", "s_curve") has x of the
    // way through a fade-in: the engine's own curve, for the Fades dialog's preview.
    Q_INVOKABLE double fadeGain(const QString& shape, double x) const;
    Q_INVOKABLE void cycleMainCounter();
    // Counter entry (Pro Tools: click the main counter, type, Enter): `text`
    // in the main counter's format. The insertion point moves there and the
    // playhead follows through transport.locate. False, with the reason on
    // the status line, for text that is not a position, and during a take:
    // the engine refuses that locate, and the insertion point would have
    // moved under a counter that shows the playhead.
    Q_INVOKABLE bool enterCounter(const QString& text);
    // The Transport window's pre- and post-roll fields: seconds, as
    // parse_roll_text() reads them, sent as transport.set_pre_roll or
    // transport.set_post_roll. False, with the reason on the status line,
    // for text that is not a length; the engine's refusal comes back there.
    bool selectedTrackFrozen() const;
    QString stereoFold() const;
    // Sends track.combine_stereo ("combine") or track.split_mono ("split")
    // with the selected tracks' ids. False, with the reason on the status
    // line, when the selection is not one the entry is offered for.
    Q_INVOKABLE bool foldStereo(const QString& what);
    QString renderWhat() const { return render_what_; }
    // "freeze", "commit", "unfreeze" or "process": the selected track (and
    // for "process" its selected range) sent to the engine as the matching
    // track.* command. `insert` (Process only, ADR-0087): the model id, in
    // decimal, of the one insert the range goes through; empty is the chain.
    Q_INVOKABLE bool renderInPlace(const QString& what, const QString& insert = QString());
    // Why a dimmed render entry cannot start, held like the engine's refusals.
    Q_INVOKABLE void refuseRender(const QString& why) { emit heldNotice(why); }
    bool rangeOnSelectedTrack() const;
    // [{id, name}] of the selected track's inserts a Process Selection can
    // run through alone: active and not bypassed, in slot order. The id is a
    // decimal string, since a JS number cannot hold every 64-bit id.
    Q_INVOKABLE QVariantList selectedTrackInserts() const;
    // Bounce Source (ADR-0263), session_model_bounce.cpp. [{id, name, tracks}]
    // of the buses an unmuted audio track goes out on, directly or through
    // other buses; the id is a decimal string. The master is the "Main" row.
    Q_INVOKABLE QVariantList bounceOutputs() const;
    // Names, "<plug-in> on <strip>", of the active inserts on what a source
    // reaches: `kind` main, output or tracks, `ids` the ids it names.
    Q_INVOKABLE QStringList bounceActiveInserts(const QString& kind, const QVariantList& ids) const;
    // ADR-0305: of those, the one-line reasons (api::plugin_offline_ok) for the
    // active inserts that run in real time only, one per reason. Empty: the
    // source renders offline. Needs the catalog (setBounceCatalog); a plug-in
    // the catalog does not list counts as native, as the engine's check does.
    Q_INVOKABLE QStringList bounceRealTimeOnlyInserts(const QString& kind,
                                                      const QVariantList& ids) const;
    void setBounceCatalog(const api::PluginCatalog& catalog);
    // The RANGE block (ADR-0302, session_model_bounce_range.cpp): `kind` whole,
    // selection, loop, custom or marker (`marker` its id); `tail` -1 follows
    // the range, 0 off, 1 on; the texts are the fields. Returns bounce_range.h's
    // plan as a map (ok, why, start, end, preroll, startText, endText, ...).
    Q_INVOKABLE QVariantMap bounceRange(const QString& kind, const QString& custom_start,
                                        const QString& custom_end, int tail,
                                        const QString& tail_text, const QString& preroll_text,
                                        qlonglong marker = 0) const;
    // "marker" with a range marker named "bounce", else "selection" when the
    // Edit selection is a range, else "whole".
    Q_INVOKABLE QString bounceRangeDefault() const;
    // The marker Marker opens on: the "bounce" range marker, else the first, else 0.
    Q_INVOKABLE qlonglong bounceRangeDefaultMarker() const;
    // The markers the picker lists, in timeline order: {id, name, range, text}.
    Q_INVOKABLE QVariantList bounceRangeMarkers() const;
    // What a Custom field accepts in the session's counter format.
    Q_INVOKABLE QString bounceRangeHint() const;
    Q_INVOKABLE bool setPreRollText(const QString& text);
    Q_INVOKABLE bool setPostRollText(const QString& text);
    // How an engine command with an argument leaves this model: the shell's
    // invokeWith(), set by link_transport().
    using SendCommand = std::function<void(const QString& command, const QString& argument)>;
    void setCommandSender(SendCommand send) {
        send_command_ = std::move(send);
        // A Pencil stroke on the waveform ends as the sample.* commands do,
        // in one sample.edit (ADR-0096 §1); no sender, and the Pencil refuses.
        if (!send_command_) {
            ctl_.set_sample_edit_sender(nullptr);
            return;
        }
        ctl_.set_sample_edit_sender([this](const std::string& argument) {
            send_command_(QStringLiteral("sample.edit"), QString::fromStdString(argument));
        });
    }
    // Whether the engine takes Consolidate on several tracks (ADR-0288).
    void setConsolidateBatch(std::function<bool()> probe) { consolidate_batch_ = std::move(probe); }
    // The engine's transport read when a command runs, the shell's
    // readTransport(), set by link_marker_locate(). None, or false from it,
    // and marker.add takes the last tick's onTransport() reading.
    using ReadTransport = std::function<bool(TransportSnapshot& out)>;
    void setTransportReader(ReadTransport read) { read_transport_ = std::move(read); }
    // The varispeed ratio the shell last sent, for Play at half speed.
    void setSpeedReader(std::function<double()> speed) { read_speed_ = std::move(speed); }
    Q_INVOKABLE void setWindow(const QString& w);

    // --- File ---
    // Save is the app.save command, so the button and the key are one path.
    Q_INVOKABLE QString sessionsFolder() const { return sessions_dir_; }
    // [{name, file, folder, current, modified (ms since epoch), date, rate,
    // tracks, missing, problem}], for the Open dashboard: the sessions
    // folder's, then the record folder's, by name, then those opened from
    // anywhere else; the dashboard orders them. Rows the operator removed
    // from the list are left out.
    Q_INVOKABLE QVariantList sessionList() const;
    // One row of it, for a file that may be in no list.
    Q_INVOKABLE QVariantMap sessionRow(const QString& file) const;
    // The same keys, for the files `file`'s session can go back to: as saved,
    // its newer autosave (`restore`), its other files and its backups.
    Q_INVOKABLE QVariantList sessionVersions(const QString& file) const;
    Q_INVOKABLE bool openVersion(const QString& file, bool restore, bool discard);
    // Whether File > Open may show a file browser: never under the kiosk.
    Q_INVOKABLE bool browseAllowed() const { return native_file_dialog_allowed_; }
    // The session file a file dialog's answer means.
    Q_INVOKABLE QString sessionFileOfUrl(const QUrl& url) const;
    // Remove from list: hides the row, never touches the session's folder.
    Q_INVOKABLE bool removeFromSessionList(const QString& file);
    Q_INVOKABLE bool openSession(const QString& file, bool discard);
    // [{name, folder, current, autosave, modified, date}]: the folders of the
    // sessions and record folders with takes or an autosave and no session
    // file (ADR-0018 §3, "After a crash"), for the Open panel.
    Q_INVOKABLE QVariantList unsavedRecordingList() const;
    // Opens one: its autosave, else an empty session with this session's
    // tracks named after the folder, loaded with the folder's path, so the engine records
    // there and offers its takes for placing.
    Q_INVOKABLE bool openRecording(const QString& folder, bool discard);
    // [{name, file, date, tracks, problem}]: the templates (ADR-0030), for
    // the New from Template browser. `date` is the file's, `tracks` -1 and
    // `problem` the reason for one that New from Template would refuse
    // (unreadable, newer than this build, another sample rate), so the
    // browser shows it as unusable instead of failing on the click.
    Q_INVOKABLE QVariantList templateList() const;
    Q_INVOKABLE QString templatesFolder() const { return templates_dir_; }
    // The first free session name for a session made from `base`.
    Q_INVOKABLE QString unusedSessionName(const QString& base) const;
    Q_INVOKABLE bool renameTemplate(const QString& from, const QString& to);
    Q_INVOKABLE bool deleteTemplate(const QString& name);
    Q_INVOKABLE bool saveAsTemplate(const QString& name, bool markers);
    Q_INVOKABLE bool newFromTemplate(const QString& file, const QString& name, bool discard);
    // The Import Audio browser's model (import_model.h), made on first use.
    Q_INVOKABLE QObject* importer();
    // The Warp panel's controller (clip.warp).
    Q_INVOKABLE QObject* warp();
    // Import Session Data (ADR-0123): the panel's model, made on first use.
    Q_INVOKABLE QObject* sessionImporter();
    // File > Import > Session: a foreign session (.ptx, .aaf, .omf, .mid)
    // converted into a new session and opened. The panel's model, made on
    // first use (foreign_import_model.h).
    Q_INVOKABLE QObject* foreignImporter();
    // False with a held refusal while a take is being recorded.
    Q_INVOKABLE bool requestSessionImport();
    bool openRecordingFolder(const QString& folder, bool discard, std::string& why);
    // File > New Session (session_new.cpp): an empty session called `name`
    // with this session's tracks, at `rate` (0: this system's) and this
    // system's bit depth, written to <sessions folder>/<name>/<name>.sonora
    // once the engine has taken it. Another rate restarts the engine at it
    // first (ADR-0270). Refused, as Open is, while a take is open, while a
    // save is in hand and over unsaved edits unless `discard`; and for a
    // name that cannot name a folder or is taken. Returns the refusal,
    // empty when the session was made or waits for the engine's rate.
    Q_INVOKABLE QString newSession(const QString& name, bool discard, int rate = 0);
    bool makeNewSession(const QString& name, bool discard, uint32_t rate, std::string& why);
    // What the New Session dialog offers: {name, where, rate, rates: [{text,
    // hz, on, why}], depths: [{text, on, why}]}. `rate` is this system's;
    // the other rates are `on` when the engine can switch to them, and the
    // depth this system runs at is the only one `on`; the others say why not.
    Q_INVOKABLE QVariantMap newSessionChoices() const;

    // --- A session at another sample rate (session_rate_switch.cpp, ADR-0270) ---
    // Pro Tools moves the interface to the rate of the session it opens. An
    // Open, a New or a New from Template at another rate asks the engine to
    // start again at it and runs once the engine's document is at that
    // rate. `available`: the engine attached runs engine.rate.switch;
    // `request`: sends it, false with `why` when it could not be sent.
    struct RateSwitcher {
        std::function<bool()> available;
        std::function<bool(uint32_t rate, std::string& why)> request;
    };
    void setRateSwitcher(RateSwitcher switcher) { rate_switcher_ = std::move(switcher); }
    bool rateSwitchAvailable() const { return rate_switcher_.available && rate_switcher_.available(); }
    // The engine refused the switch: the open waiting on it is dropped and
    // the reason held.
    void rateSwitchRefused(const QString& why);
    // The rate an open is waiting for the engine to run at; 0 for none.
    uint32_t rateSwitchPending() const { return rate_open_.rate; }

    // --- Mix window ---
    Q_INVOKABLE qreal faderPosition(qreal db) const;
    Q_INVOKABLE QString gainText(qreal db) const;
    Q_INVOKABLE QString panText(qreal pan) const;
    // track -1 is the monitor bus.
    // The two readings QML makes of a pointer event: the group override
    // (Ctrl+Shift) and fine adjust (Ctrl alone: the override is not a fine move).
    Q_INVOKABLE bool overridesGroup(int modifiers) const { return overrideGroup(modifiers); }
    Q_INVOKABLE bool fineAdjust(int modifiers) const {
        return (modifiers & Qt::ControlModifier) != 0 && !overrideGroup(modifiers);
    }
    // `modifiers` (Qt::KeyboardModifiers): Ctrl+Shift moves this track alone.
    Q_INVOKABLE void faderDrag(int track, qreal dy, qreal travel, bool fine, int modifiers = 0);
    Q_INVOKABLE void resetGain(int track, int modifiers = 0);
    Q_INVOKABLE void setGain(int track, qreal db, int modifiers = 0);
    Q_INVOKABLE void panDrag(int track, qreal dx, qreal width, int modifiers = 0);
    Q_INVOKABLE void resetPan(int track, int modifiers = 0);
    // The track menu's "This Track Only" entries: "mute" or "solo" on one
    // track, its group untouched; and whether the track is in a group that is on.
    Q_INVOKABLE bool toggleAlone(const QString& what, int track);
    Q_INVOKABLE bool inActiveGroup(int track) const;
    // A strip's gain and pan in the document, by display track (-1: the
    // monitor bus's gain); 0 for a track that has no mix entry.
    float stripGain(int track) const;
    float stripPan(int track) const;
    // The track a strip shows (kNoId past the last), and where a track is
    // shown now (-1 when it is not), so a gesture can hold the track rather
    // than the strip it began on.
    model::Id trackId(int track) const;
    // trackId for QML: the id mix.stems names a track by.
    Q_INVOKABLE qulonglong trackIdAt(int track) const { return trackId(track); }
    int trackIndex(model::Id id) const;
    // TimelineDocument::session_generation: changes when the document may
    // be another session, or the engine's copy again after a reconnection.
    uint64_t sessionGeneration() const { return doc_.session_generation(); }

    // Pixel geometry the timeline item draws, for the scene builders.
    // `waves` false keeps out.waves (ADR-0377 §1); `dpr` is the device pixel
    // ratio of the item's own window (§3).
    void buildTimeline(Scene& out, bool waves = true, double dpr = 1.0) const;
    // The sources the engine cannot open (ADR-0301): their clips are drawn
    // hatched. Not owned; `changed` redraws the content.
    void setMissingSources(const std::set<model::Id>* ids) { missing_sources_ = ids; }
    void missingSourcesChanged();
    void buildOverlay(std::vector<SceneRect>& out) const;
    // The automation lane a drag is editing, alone (ADR-0364 §5).
    void buildDragLane(Scene& out) const;
    void buildRuler(TimeFormat fmt, double height, Scene& out) const;
    void buildMarkerRuler(double height, Scene& out) const;
    void buildConductorRuler(ConductorRuler kind, double height, Scene& out) const;

signals:
    void windowChanged();
    void contentChanged();
    // The engine named another session folder; after sessionOpened, not
    // before it, so what is read from the folder is read again here.
    void engineFolderChanged();
    void editStateChanged();
    void renderWhatChanged();
    void selectionChanged();
    void viewChanged();
    void hscrollChanged();
    void rowsChanged();
    void mixChanged();
    void counterChanged();
    void sessionChanged();
    // Another session was opened (not a refused Open, not a save): the
    // per-session view state of the windows goes back to its defaults.
    void sessionOpened();
    // A Save As finished: the same session, in another folder.
    void savedAs();
    // A named session was opened or saved: the launch's "last session".
    void lastSessionChanged(const QString& file);
    void restoredChanged();
    void repairsChanged();
    void undoHistoryOpenChanged();
    void markersChanged();
    void groupsListOpenChanged();
    void hiddenStripsChanged();
    void eventListOpenChanged();
    void eventListChanged();
    void memoryLocationsOpenChanged();
    void latencyOpenChanged();
    void bounceOpenChanged();
    void bounceStartSourceChanged();
    void stepSequencerOpenChanged();
    void loopsOpenChanged();
    void syncTracksRequested();
    void drumKitsRequested();
    void preferencesChanged();
    void windowConfigsChanged();
    void windowConfigsOpenChanged();
    // A recalled configuration moved the floating windows: read
    // windowPlace() again for each.
    void windowPlacesRecalled();
    void tempoTrackChanged();
    void guidesChanged();
    void clipGainLineChanged();
    // tempo.edit without a text: the dialog opens offering the tempo in
    // force at the range start or the insertion point.
    void warpRequested();
    void tempoRequested(const QString& current);
    // session.key without a text: the dialog opens offering the key ("none").
    void sessionKeyRequested(const QString& current);
    // marker.add with no name, stopped: the window asks for one, offering
    // `name`, and sends marker.add again with it. `what` says where the
    // marker goes ("at 5|1|000", "from 5|1|000 to 9|1|000").
    void markerRequested(const QString& name, const QString& what, bool range);
    // A refusal from a mouse gesture, for the status line. Keys report
    // through the router.
    void refused(const QString& why);
    // The transport started, stopped or its playhead moved (onTransport).
    void transportMoved();
    // Something done that the operator should see confirmed: "Saved ...".
    void notice(const QString& text);
    // Why an Open did not happen, held until the next Open (empty).
    void openNotice(const QString& text);
    // edit.repeat without a count, with something to repeat: the window
    // asks for the number, offering `count` (the last one used), and sends
    // edit.repeat again with it. `what` says what one copy is ("2.000 s of
    // Gtr"), so the number is asked about something the operator can see.
    void repeatRequested(int count, const QString& what);
    // A click on a region in Spot mode, or edit.spot with no time: the window
    // asks where `name` starts, offering `start` in the main counter's
    // format, and sends edit.spot again with the time typed.
    void spotRequested(const QString& name, const QString& start);
    // track.new without a count: the window asks how many, offering 1.
    void newTracksRequested();
    // track.delete on tracks that hold clips: the window asks `prompt` and
    // sends track.delete again, with the argument "confirmed", on Delete.
    void deleteTracksRequested(int track, const QString& prompt);
    // edit.remove_unused_tracks: the window shows `names`, each ticked as
    // `ticked` says (a bool per row), and on Remove sends the command again
    // with "confirmed:" and the `ids` of the rows still ticked.
    void removeUnusedTracksRequested(const QStringList& names, const QStringList& ids,
                                     const QVariantList& ticked);
    void inputOfferChanged();
    // track.playlist_rename without a name: the window asks, offering the
    // active playlist's.
    void playlistRenameRequested(int track, const QString& current);
    // track.rename or region.rename without a name: the window asks,
    // offering the current one. `track` is -1 for the selected region.
    void nameRequested(int track, const QString& current);
    // track.colour or region.colour without a colour: the palette opens on
    // the track (or, -1, the selected region), its colour marked; `current`
    // is a palette index, or -1 for a region wearing its track's.
    void colourRequested(int track, int current);
    // clip.gain without a level: the dialog opens on the selected clip's
    // current gain in dB.
    void clipGainRequested(double current);
    // edit.fades without an argument: what the selection would fade
    // ("fade_in", "fade_out" or "crossfade"), the shape and alignment it
    // opens on, its length in ms, and whether one is already there.
    void fadesRequested(const QString& kind, const QString& shape, double ms,
                        const QString& align, bool existing);
    // automation.dip without an argument: the values the dialog opens on
    // (dB, ramp in and out in ms, "volume" or "trim") and how many tracks the
    // range reaches. The range was checked before this is emitted.
    void automationDipRequested(double db, double inMs, double outMs, const QString& lane,
                                int tracks);
    void trackRefusalChanged();
    // app.save_as or app.save_copy_in without a name: the window asks for
    // one, offering `name` (the first free one), and says where it goes.
    void saveAsRequested(bool copy, const QString& name, const QString& where);
    // app.save_as_template without a name: the window asks for one,
    // offering `name` (the first free one in `where`, the templates folder).
    void saveAsTemplateRequested(const QString& name, const QString& where);
    // app.new_from_template: the window shows the template browser.
    void templateBrowserRequested();
    // session.import_audio: the window shows the Import Audio browser.
    void importBrowserRequested();
    void importSessionRequested();
    void templateMarkersChanged();
    // What the operator must see and may not be looking at when it happens:
    // a Save As the engine refused after the dialog closed. Held in the
    // shell's notice list until dismissed.
    void heldNotice(const QString& text);
    // group.new without a name: the New Group dialog opens on the selection.
    void groupDialogRequested(const QString& name, int tracks);
    void arrangementNoticeChanged();
    void copyWithAudioChanged();
    void routingRefusalChanged();

private:
    // A track command through the controller, `run_op`, checked here first
    // against the engine's tracks with the order it would leave (0 for a
    // track not made yet): past the engine's count, or moving or deleting a
    // track a take records (held).
    // run(), with a refusal also held: the Groups list and the name drag.
    bool held(bool ok, const std::string& why);
    bool trackCommand(const std::function<bool(std::string&)>& run_op,
                      const std::vector<model::Id>& after, std::string& why);
    void setTrackRefusal(const QString& why);
    // track.new with a row spec (session_model_new_tracks.cpp).
    bool makeTracks(const std::string& argument, std::string& why);
    static std::string delete_tracks_prompt(const TracksAtRisk& risk);
    void setRoutingRefusal(const QString& why);
    // A playlist command on row `track` through the controller. One that
    // would choose another playlist for a track a take records is refused
    // here first, and held (ADR-0026 §4).
    bool playlistCommand(int track, bool chooses, const std::function<bool(std::string&)>& run_op,
                         std::string& why);
    // installCommands() by topic (session_model_commands*.cpp). `simple`
    // installs a handler that re-publishes (sync()) once it has run.
    using SimpleHandler = std::function<bool(const CommandContext&, std::string&)>;
    using InstallSimple = std::function<void(const char*, SimpleHandler)>;
    void installEditStateCommands(CommandRegistry& local, const InstallSimple& simple);
    void installTrackMenuCommands(CommandRegistry& local, const InstallSimple& simple);
    void installNameCommands(CommandRegistry& local, const InstallSimple& simple);
    void installClipCommands(CommandRegistry& local, const InstallSimple& simple);
    void installFadeCommands(CommandRegistry& local, const InstallSimple& simple);
    void installAutomationDipCommands(CommandRegistry& local, const InstallSimple& simple);
    void installAutomationClearCommands(CommandRegistry& local, const InstallSimple& simple);
    void installRangeTransferCommands(CommandRegistry& local, const InstallSimple& simple);
    void installLaneScaleCommands(const InstallSimple& simple);
    // session_model_commands_timeline.cpp
    void installTimelineCommands(const InstallSimple& simple);
    void installTransportMoves(const InstallSimple& simple);
    bool moveOrigin(model::Frames& from, std::string& why) const;
    bool zoomPreset(const std::string& argument, std::string& why);
    // tool.trim.* , tool.grab.*, tool.mode.next (session_model_tool_modes.cpp, ADR-0376).
    void installToolModeCommands(const InstallSimple& simple);
    // Keeps the sub-modes in the preferences file, as a Preferences choice is.
    void rememberToolModes();
    void installCompingCommands(CommandRegistry& local, const InstallSimple& simple);
    void installWindowCommands(CommandRegistry& local, const InstallSimple& simple);
    void installEditCommands(CommandRegistry& local, const InstallSimple& simple);
    void installFileCommands(CommandRegistry& local, const InstallSimple& simple);
    // session_model_unused_tracks.cpp (ADR-0358 §5).
    void installUnusedTrackCommands(const InstallSimple& simple);
    void askRemoveUnusedTracks();
    bool removeUnusedTracks(const std::string& argument, std::string& why);
    // The track a track command acts on: the one given, else the selected.
    int commandRow(const CommandContext& ctx) const;
    // Re-publishes what changed since the last call and marks the items.
    void sync();
    bool run(bool ok, const std::string& why);
    // The open session is the one to come back to, and to list.
    void rememberSession();
    // Asks where the selected region starts (spotRequested); refused when
    // none is selected.
    bool askSpot();
    bool setRollText(bool pre, const QString& text);
    void updateCounters(bool force);
    // The save itself, once the document holds what the file must;
    // `caution` is said with the result. True when it was done, or handed to
    // the engine, whose answer is then said on its own.
    bool writeSession(std::string& why, std::string caution);
    // Where a Save As or Save Copy In goes.
    struct SaveAsTarget {
        QString file;
        QString name;
        bool copy = false;
        bool audio = true;
        // Save as Template: template_of() is written, never the session.
        bool as_template = false;
        bool markers = false;
    };
    // Where Save As puts a new folder: beside the engine's, on its
    // filesystem, unless that is a template's folder (a New from Template
    // whose Save As failed); then, as with no engine folder, the sessions
    // folder.
    QString saveAsRoot() const;
    // The engine's folder is one of the templates folder's.
    bool inTemplateFolder() const;
    // Whether the template `name` may be renamed or deleted now; why not.
    bool templateIsFree(const QString& name, std::string& why) const;
    // Whether `name` is a real folder directly in the templates folder, not
    // a link and not the sessions folder's (#291 B1); why not.
    bool templateFolderSafe(const QString& name, std::string& why) const;
    // Sends after_open_'s Save As once the engine has taken the Load.
    void saveAfterOpen();
    // saveSession() and saveSessionAs()'s common part: the plugins' state,
    // then `write`.
    bool flushThenWrite(std::string& why, std::function<bool(std::string&, std::string)> write);
    bool writeSessionAs(const SaveAsTarget& target, std::string& why, std::string caution);
    // What a save the engine has answered leaves behind.
    struct Written {
        QString file;
        std::string bytes;
        uint64_t generation = 0;
        uint64_t revision = 0;   // the document's when the bytes were made
        bool rename = false;
        model::SessionSettings settings;   // the name and id the file holds, when renamed
        std::string caution;
    };
    bool finishSave(bool ok, const std::string& message, Written w, std::string& why);
    QString newSessionRoot() const;

    TimelineDocument& doc_;
    const PeakSource& peaks_;
    bool synthetic_peaks_;
    QString sessions_dir_;
    bool native_file_dialog_allowed_ = true;
    QString record_folder_;
    QString templates_dir_;
    QString engine_folder_;
    const std::set<model::Id>* missing_sources_ = nullptr;
    // The fine-zoom waveform's blocks (ADR-0377 §5), shared_ptr so this
    // header needs only the declaration.
    std::shared_ptr<FineWaveCache> fine_waves_;
    // Catalog plug-ins that run in real time only, by format and id, with
    // the reason an offline bounce names (ADR-0305).
    std::map<std::string, std::string> realtime_only_;
    void forBounceStrips(const QString& kind, const QVariantList& ids,
                         const std::function<void(const std::vector<model::Insert>&,
                                                  const std::string&)>& fn) const;
    bool engine_untitled_ = false;
    // What the saves of this window have hashed, so serialize() hashes only
    // what changed since (ADR-0015 §3).
    model::SequenceDigests digests_;
    QString file_;                 // empty until the session is saved or opened
    uint64_t saved_revision_ = 0;  // the revision the file holds
    uint64_t save_generation_ = 0;
    std::string saved_bytes_;      // what the file holds, to skip a save that changes nothing
    bool save_waiting_ = false;    // a save waits for the plugins' state
    bool save_writing_ = false;    // a save waits for the engine to write it
    uint64_t write_ticket_ = 0;    // which save the engine's answer is for
    QElapsedTimer write_wait_;
    uint64_t save_ticket_ = 0;     // which save a flush answers, so an abandoned one is ignored
    QElapsedTimer save_wait_;
    qint64 flush_patience_ms_ = 10'000;
    bool copy_with_audio_ = true;
    bool template_markers_ = false;
    // New from Template's Save As, sent once the engine has taken the Load
    // of the template's folder: sent with the Load, it would run against the
    // session the engine kept if it refused the Load.
    std::optional<SaveAsTarget> after_open_;
    // From New from Template until its Save As is answered: Record is
    // refused (commandRefusal), so no take starts in the template's folder.
    bool making_from_template_ = false;
    EditController ctl_;
    ImportModel* import_ = nullptr;
    std::unique_ptr<DiskImportPlanner> session_planner_;
    std::unique_ptr<DiskImportCopier> session_copier_;
    std::unique_ptr<ControllerImportApplier> session_applier_;
    SessionImportModel* session_import_ = nullptr;
    std::unique_ptr<InterchangeConverter> foreign_converter_;
    ForeignImportModel* foreign_import_ = nullptr;
    std::vector<SceneItem*> items_;
    QString window_ = QStringLiteral("edit");
    bool undo_history_open_ = false;
    bool memory_locations_open_ = false;
    bool groups_list_open_ = false;
    TrackViewStore& strip_views() const;
    TrackViewStore* strip_views_ = nullptr;
    mutable std::shared_ptr<TrackViewStore> own_strip_views_;
    bool event_list_open_ = false;
    int seen_event_lane_ = 0;
    bool latency_open_ = false;
    bool bounce_open_ = false;
    QString bounce_start_source_;
    bool step_sequencer_open_ = false;
    bool loops_open_ = false;
    bool sync_tracks_available_ = false;
    bool drum_kits_available_ = false;
    bool prefs_open_ = false;
    Preferences prefs_;
    uint64_t restored_at_ = 0;   // unix ms of the autosave shown, 0 = the saved file
    AutosaveStamp* stamp_ = nullptr;
    void clearRestored();
    void noteRestored(uint64_t at_ms);
    QString prefs_file_, prefs_refusal_;
    void applyPreferences();
    // Click and Count Off are toggles: planned against the last state block.
    void applyTransportPrefs();
    void noteEngineToggles(const TransportSnapshot& t, bool alive);
    bool engine_alive_ = false, engine_click_ = false, engine_count_off_ = false;
    bool transport_prefs_pending_ = true;
    void setCounterFormat(TimeFormat main);
    QString render_what_;
    bool window_configs_open_ = false;
    WindowLayouts layouts_;
    QString layouts_file_;
    MarkerViews marker_views_;
    QString marker_views_file_;
    void releaseMarker();
    bool markerViewsEdit(int row, const std::function<bool(model::Id, std::string&)>& act);
    std::function<void(bool)> transport_open_hook_;
    bool tempo_track_ = false;
    QVariantMap seen_guides_;
    void syncGuides();
    void markPress(Drag::Kind before);

    QVariantList repairs_;
    void setRepairs(QVariantList r);

    // What the window named before the Open the engine has not answered,
    // given back if the engine refuses it.
    struct BeforeOpen {
        bool valid = false;
        QString opened;   // the file that Open named
        QString file;
        uint64_t saved_revision = 0;
        uint64_t save_generation = 0;
        std::string saved_bytes;
        QVariantList repairs;
        uint64_t restored_at = 0;
    };
    BeforeOpen before_open_;
    // The open waiting for the engine at its rate (ADR-0270): `retry` runs
    // it, with the operator's discard already given.
    struct RateOpen {
        uint32_t rate = 0;
        QString what;
        std::function<bool(std::string&)> retry;
    };
    RateSwitcher rate_switcher_;
    RateOpen rate_open_;
    // Asks the engine for `rate` and keeps `retry` until it runs at it, or
    // refuses with `why` (the session's rate against this system's, and
    // why the engine cannot move) when it cannot.
    bool switchRateThen(uint32_t rate, const QString& what, std::function<bool(std::string&)> retry,
                        const std::string& refusal, std::string& why);
    // From documentUpdated(): the waiting open, once the document is at its
    // rate, queued to run after the engine poll (runRateOpen).
    void followRateSwitch();
    void runRateOpen();
    bool rate_retry_queued_ = false;
    // A sync asked from inside a layout pass, to run after it (viewportResized).
    bool viewport_sync_pending_ = false;
    SendCommand send_command_;
    std::function<bool()> consolidate_batch_;
    ReadTransport read_transport_;
    std::function<double()> read_speed_;
    HalfSpeedPlay half_speed_{
        [this](const char* command, const std::string& argument) {
            if (send_command_) {
                send_command_(QString::fromLatin1(command), QString::fromStdString(argument));
            }
        },
        [this]() { return read_speed_ ? read_speed_() : 0.0; }};
    // Seconds a pixel, wide to close: a song, a section, a bar, a hit, its edge.
    std::array<double, 5> zoom_presets_{0.1, 0.025, 0.005, 0.0005, 0.00005};
    WarpController* warp_ = nullptr;

    TransportOverlay overlay_;
    // Per session: cleared when one opens, so a take never lands on
    // another session's lanes.
    LiveTake live_;
    std::vector<bool> live_armed_, live_audio_;   // kept, so a tick allocates nothing
    std::function<std::vector<bool>()> engine_armed_;
    std::function<int()> engine_track_count_;
    std::function<int()> capture_channels_;
    std::function<DeviceOutputs()> device_;
    int input_offer_ = 0;
    QString track_refusal_;
    QString routing_refusal_;
    QString arrangement_notice_;
    TimeFormat main_fmt_ = TimeFormat::BarsBeats;
    TimeFormat sub_fmt_ = TimeFormat::MinSec;
    QString main_counter_, sub_counter_;
    unsigned transport_ticks_ = 0;

    // What was last published, to emit only on change.
    uint64_t seen_revision_ = UINT64_MAX;
    bool seen_dirty_ = false;
    int seen_mode_ = -1, seen_tool_ = -1, seen_grid_ = -1, seen_fades_ = -1;
    uint64_t seen_clip_ = UINT64_MAX;
    int seen_follows_ = -1;
    Selection seen_sel_;
    bool seen_sel_valid_ = false;
    ViewState seen_view_;
    bool seen_view_valid_ = false;
    Drag seen_drag_;
    EditController::LaneSelection seen_lane_;
};

}  // namespace sonora::ui
