// SPDX-License-Identifier: GPL-3.0-or-later
//
// Qt face of the Drum Kit Maker (ADR-0400, docs/design/drum-trigger.md
// section 2) and of the list of kits the AS Drum Trigger panel shows. The
// decisions are ui/drum_kit's and common/drumkit's; this shows them, plays
// files through the engine's preview voice (loop.preview.start) and loads a
// kit into the plug-in (plugin.file.set: one undo step, Timing being Aligned
// by default).
//
// The analyser runs behind KitRunner, polled from a timer on the interface
// thread; nothing here is the audio thread or waits for it. A refusal the
// operator must see is a held notice: in the window while it is open, else
// the shell's.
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

#include "sonora/drumkit/kit_library.h"
#include "sonora/ui_drum_kit/audio_browser.h"
#include "sonora/ui_drum_kit/hit_set.h"
#include "sonora/ui_drum_kit/kit_runner.h"
#include "sonora/ui_drum_kit/review_model.h"
#include "sonora/ui_drum_kit/words.h"

class QQuickItem;

namespace sonora::ui {

class DrumKitController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap labels READ labels CONSTANT)
    // {key, label, add, only}, in the kit's order; the keys are drumkit's words.
    Q_PROPERTY(QVariantList drums READ drums CONSTANT)
    Q_PROPERTY(QVariantMap view READ view NOTIFY changed)
    Q_PROPERTY(QVariantMap browser READ browser NOTIFY browserChanged)
    Q_PROPERTY(QVariantList hits READ hits NOTIFY changed)
    // {path, name, detail, problem, userKit, drums: [keys]}
    Q_PROPERTY(QVariantList kits READ kits NOTIFY kitsChanged)

public:
    struct Target {
        std::uint64_t insert = 0;
        std::string plugin;  // the plug-in's id
        std::string name;    // the track's
    };

    struct Hooks {
        // The insert at (track, slot) of the mixer; false when there is none.
        std::function<bool(int track, int slot, Target& out)> target;
        // Queues an Engine-domain command; its seq, or 0 when not sent.
        std::function<std::uint64_t(const std::string& command, const std::string& argument)> send;
        std::function<bool()> preview_available, files_available, recording;
        // A notice outside the window.
        std::function<void(const std::string&)> hold;
        std::function<void(const std::string& folder)> remember_folder;
        drumkit::KitFolders folders;
        std::string work_dir;    // scratch files, removed on close
        std::string start_folder;
        bool portuguese = false;
    };

    using RunnerFactory = std::function<std::unique_ptr<ui_drum_kit::KitRunner>(std::string& why)>;

    DrumKitController(Hooks hooks, RunnerFactory runner, QObject* parent = nullptr);
    ~DrumKitController() override;

    QVariantMap labels() const { return labels_; }
    QVariantList drums() const { return drums_; }
    QVariantMap view() const { return view_; }
    QVariantMap browser() const { return browser_view_; }
    QVariantList hits() const { return hits_; }
    QVariantList kits() const { return kits_; }

    // --- the window -----------------------------------------------------------
    // A new window session; `slot` < 0: not opened from a plug-in.
    // False when it was open already: the work in it stays, only the plug-in
    // that Load goes to changes.
    Q_INVOKABLE bool open(int track, int slot);
    // False when it must stay open (unsaved choices, said once).
    Q_INVOKABLE bool close();
    Q_INVOKABLE void setTab(const QString& tab);  // "files", "song", "kits"
    Q_INVOKABLE void setName(const QString& name);
    Q_INVOKABLE void dismissNotice();
    // For the plug-in's "Make a kit..." button and the menus.
    Q_INVOKABLE void openMaker(int track, int slot) { emit openRequested(track, slot); }
    // Whether (track, slot) holds AS Drum Trigger.
    Q_INVOKABLE bool isTrigger(int track, int slot) const;
    // The session changed: nothing of the last one stays.
    void reset();

    // --- files ------------------------------------------------------------------
    Q_INVOKABLE void go(const QString& folder);
    Q_INVOKABLE void up();
    Q_INVOKABLE void addHit(const QString& path, const QString& drum);
    Q_INVOKABLE void removeHit(const QString& drum, int index);
    Q_INVOKABLE void playFile(const QString& path);
    Q_INVOKABLE void stopPlay();

    // --- a song -----------------------------------------------------------------
    Q_INVOKABLE void setSource(const QString& path);
    Q_INVOKABLE void setKind(const QString& kind);  // "mix", "drums" or a drum's key
    Q_INVOKABLE void setRegion(const QString& from, const QString& to);
    Q_INVOKABLE void analyze();
    Q_INVOKABLE void stopRun();
    Q_INVOKABLE void setDrum(const QString& drum);
    Q_INVOKABLE void nextDrum();
    Q_INVOKABLE void select(int id);
    Q_INVOKABLE void step(int delta);  // and plays it
    Q_INVOKABLE void accept();
    Q_INVOKABLE void reject();
    Q_INVOKABLE void resetHit();
    Q_INVOKABLE void useSelected();
    Q_INVOKABLE void setMode(const QString& drum, const QString& mode);  // "single", "composite", "set", "none"
    Q_INVOKABLE void undo();
    Q_INVOKABLE void playSelected();
    Q_INVOKABLE void playComposite();
    Q_INVOKABLE void playInSong();

    // --- kits -------------------------------------------------------------------
    Q_INVOKABLE void save(bool replace);
    Q_INVOKABLE void saveAndLoad();
    Q_INVOKABLE void refreshKits();
    Q_INVOKABLE void playKit(const QString& path, const QString& drum);
    Q_INVOKABLE void deleteKit(const QString& path);
    // Into the plug-in the window was opened from, or into (track, slot).
    Q_INVOKABLE void loadKit(const QString& path);
    Q_INVOKABLE void loadKitInto(int track, int slot, const QString& path);

    // --- the engine's answers -----------------------------------------------------
    // False for a seq this object did not send.
    bool onPreviewReply(std::uint64_t seq, bool ok, const std::string& message);
    bool onFileReply(std::uint64_t seq, bool ok, const std::string& message);
    void onPreviewEnded(const std::string& path);

    // Tests: runs the timer's work now.
    void pollNow() { poll(); }

signals:
    void changed();
    void browserChanged();
    void kitsChanged();
    void openRequested(int track, int slot);
    void closeRequested();

private:
    const ui_drum_kit::Words& w() const { return ui_drum_kit::words(hooks_.portuguese); }
    void say(const std::string& notice);
    void refresh();
    void refresh_hits();
    void refresh_browser();
    void discard();
    void start(int track, int slot);
    void retarget(int track, int slot);
    void preview(const std::string& path);
    void audition(const std::string& id);
    void poll();
    void poll_audition();
    // The kit on screen, saved; empty when it could not be (said) or when a
    // build has to run first (saves when it ends).
    void begin_save(bool replace, bool then_load);
    void store(const drumkit::DrumKit& kit, const std::string& changes);
    void load_into(const Target& target, const std::string& path);
    ui_drum_kit::KitRunner* runner(std::unique_ptr<ui_drum_kit::KitRunner>& slot);

    Hooks hooks_;
    RunnerFactory factory_;
    std::unique_ptr<ui_drum_kit::KitRunner> runner_, audition_runner_;
    std::unique_ptr<ui_drum_kit::ReviewModel> review_;
    ui_drum_kit::HitSet set_;
    ui_drum_kit::AudioBrowser files_;
    Target target_;
    QString tab_ = QStringLiteral("files");
    std::string name_, notice_, playing_path_, audition_out_, taken_name_;
    bool open_ = false, confirm_close_ = false, set_dirty_ = false;
    bool save_replace_ = false, save_then_load_ = false;
    std::uint64_t preview_seq_ = 0, load_seq_ = 0;
    QTimer timer_;
    QVariantMap labels_, view_, browser_view_;
    QVariantList drums_, hits_, kits_;
};

// Sets the window's `drumKits` property; the caller keeps the result alive.
std::unique_ptr<DrumKitController> attach_drum_kit(QQuickItem* root, DrumKitController::Hooks hooks,
                                                   DrumKitController::RunnerFactory runner);

}  // namespace sonora::ui
