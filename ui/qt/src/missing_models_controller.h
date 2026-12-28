// SPDX-License-Identifier: GPL-3.0-or-later
//
// The dialog a session opens with when it names captures or responses it
// does not hold (ui_tone_match missing_models.h). The session is open and
// plays: the affected plug-ins pass their signal through. Each item offers
// the tone library's copy when the library has the same file, and Locate for
// a file the operator points at (taken only when it is the same file, and
// imported into the library when asked). The repair is plugin.file.set
// (ADR-0345); the item leaves the list when the engine answers that the
// slot holds the file.
#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "sonora/model/model.h"
#include "sonora/ui_tone_match/missing_models.h"
#include "trim_files.h"

namespace sonora::ui {

class MissingModelsController : public QObject {
    Q_OBJECT
    // [{index, track, plugin, file, kind, problem, inLibrary, libraryName,
    //   note, busy}]
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    Q_PROPERTY(bool open READ open NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)

public:
    struct Source {
        std::function<std::string()> folder;                    // the open session's folder; empty: none
        std::function<const model::Snapshot&()> snapshot;
    };

    explicit MissingModelsController(Source source, QObject* parent = nullptr);

    void setLink(TrimFiles::Link link);
    void setRoot(const std::string& root);
    bool onReply(uint64_t seq, bool ok, const std::string& message);

    QVariantList items() const { return items_; }
    bool open() const { return open_ && !missing_.empty(); }
    int count() const { return static_cast<int>(missing_.size()); }

    // A session opened: look at what its states name. Opens the dialog when
    // something is missing.
    Q_INVOKABLE void check();
    // A session opened. Its document may reach the interface a moment after
    // the signal, so the check runs now and again at each document change
    // until one has seen the session's inserts (never on a timer).
    void sessionOpened();
    void documentChanged();
    // The engine says where the session is after the open: what was checked
    // against the folder before that is checked again.
    void folderChanged();
    Q_INVOKABLE void useLibrary(int index);
    // `url`: the file the operator chose. `import`: also add it to the library.
    Q_INVOKABLE void locate(int index, const QString& url, bool import);
    // Closes the dialog; the list stays for reopen() and the plug-ins keep
    // passing their signal through.
    Q_INVOKABLE void dismiss();
    Q_INVOKABLE void reopen();

signals:
    void changed();

private:
    void send(int index, const ui_tone_match::RelinkAnswer& answer);
    void flush();
    void rebuild();

    Source source_;
    std::unique_ptr<TrimFiles> files_;
    ui_tone_match::SharedShelf shelf_;
    std::vector<ui_tone_match::MissingModel> missing_;
    std::map<std::string, std::string> notes_;    // by session path: the last answer's text
    std::map<std::string, std::string> waiting_;  // by session path: the file to send once the slots are known
    QVariantList items_;
    bool open_ = false;
    bool armed_ = false;
};

}  // namespace sonora::ui
