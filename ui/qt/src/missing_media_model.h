// SPDX-License-Identifier: GPL-3.0-or-later
//
// Missing audio files (ADR-0301, protocol 104): a source the engine cannot
// open plays silence for its clips, and this model is what the operator sees
// of it. The engine's MissingMedia event is a standing set, replaced whole;
// this keeps it, lists one entry per file for the Notifications panel, and
// offers the two actions: Locate (pick the file; a RelinkSource is sent) and
// Skip (keep the silence, quieten the notice).
//
// Locate is not undone by the engine's history: the source pool is outside
// edit undo (ADR-0009), so the model remembers the path each Locate replaced
// and "Undo Locate" sends RelinkSource with it back.
//
// Nothing deletes a source or a clip. A refusal is held in `refusal` until
// the next action or a new session, never the 2.5 s status line: the operator
// chose a file and must be told why nothing came of it.
#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "missing_media_files.h"
#include "sonora/api/messages.h"
#include "sonora/api/missing_media.h"
#include "sonora/model/model.h"
#include "sonora/model/operations.h"

namespace sonora::ui {

class MissingMediaModel : public QObject {
    Q_OBJECT
    // One map per missing file: sourceId, text, path, reason, clips, skipped.
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    // How many files are missing, skipped ones included.
    Q_PROPERTY(int count READ count NOTIFY changed)
    // What the Notifications panel lists: the files not yet skipped, as
    // warnings (one summary line above kIndividualMax), and the skipped ones.
    Q_PROPERTY(QStringList notices READ notices NOTIFY changed)
    Q_PROPERTY(QStringList skippedNotices READ skippedNotices NOTIFY changed)
    Q_PROPERTY(QString refusal READ refusal NOTIFY changed)
    // The list dialog, and the file being chosen for in it (0: none).
    Q_PROPERTY(bool listOpen READ listOpen WRITE setListOpen NOTIFY listChanged)
    Q_PROPERTY(double locating READ locating NOTIFY listChanged)
    Q_PROPERTY(QString locatingName READ locatingName NOTIFY listChanged)
    Q_PROPERTY(QString browseFolder READ browseFolder NOTIFY listChanged)
    Q_PROPERTY(QVariantList browseEntries READ browseEntries NOTIFY listChanged)
    Q_PROPERTY(bool canUndoLocate READ canUndoLocate NOTIFY changed)
    Q_PROPERTY(QString undoText READ undoText NOTIFY changed)

public:
    static constexpr int kIndividualMax = 5;

    struct Hooks {
        // Applies an operation to the document (the engine's, by its replica).
        std::function<bool(const model::Operation&, std::string& why)> submit;
        std::function<QString()> session_folder;
        std::function<bool()> recording;
    };

    explicit MissingMediaModel(Hooks hooks, QObject* parent = nullptr);

    // Every MissingMedia event, in order. One this version cannot read is
    // refused, loudly, and the set as it stood is kept.
    void on_event(const api::EngineEvent& e);
    // A session was opened: what the last one skipped, located or refused is
    // not this one's. The set stays; the engine replaces it with its own.
    Q_INVOKABLE void reset();

    // For the Edit window's hatching: every missing source, skipped or not,
    // as their clips are silent either way.
    const std::set<model::Id>& sourceIds() const { return ids_; }

    QVariantList entries() const;
    int count() const { return static_cast<int>(sources_.size()); }
    QStringList notices() const { return summarise(false); }
    QStringList skippedNotices() const { return summarise(true); }
    QString refusal() const { return refusal_; }
    bool listOpen() const { return list_open_; }
    void setListOpen(bool on);
    double locating() const { return static_cast<double>(locating_); }
    QString locatingName() const;
    QString browseFolder() const { return QString::fromStdString(browse_dir_); }
    QVariantList browseEntries() const;
    bool canUndoLocate() const { return !undo_.empty(); }
    QString undoText() const;

    // Locate for file `source`: sends RelinkSource for `file`, copied into
    // the session first when it lies outside it. False, refusal() saying why.
    Q_INVOKABLE bool locate(double source, const QString& file);
    Q_INVOKABLE bool undoLocate();
    Q_INVOKABLE void skip(double source);
    // The notices' buttons name an entry by its text: a summary line (more
    // than kIndividualMax files) acts on the whole list.
    Q_INVOKABLE void locateText(const QString& text);
    Q_INVOKABLE void skipText(const QString& text);

    // The browser in the list dialog: choosing a file for `source`.
    Q_INVOKABLE void beginLocate(double source);
    Q_INVOKABLE void cancelLocate();
    Q_INVOKABLE void browse(const QString& dir);
    Q_INVOKABLE void browseUp();
    Q_INVOKABLE bool chooseFile(const QString& file);

signals:
    void changed();
    void listChanged();
    // The set of missing sources changed: the Edit window redraws.
    void sourcesChanged();

private:
    struct Located {
        model::Id source = 0;
        std::string was;    // the path it replaced
        std::string name;
    };

    const api::MissingSource* find(uint64_t id) const;
    QStringList summarise(bool skipped) const;
    static QString text_of(const api::MissingSource& s);
    bool refuse(const QString& why);
    bool send(model::Id source, const std::string& path, std::string& why);
    std::vector<const api::MissingSource*> listed(bool skipped) const;

    Hooks hooks_;
    std::vector<api::MissingSource> sources_;
    uint64_t total_ = 0;
    std::set<model::Id> ids_;
    std::set<uint64_t> skipped_;
    std::vector<Located> undo_;
    QString refusal_;
    bool list_open_ = false;
    uint64_t locating_ = 0;
    std::string browse_dir_;
};

}  // namespace sonora::ui
