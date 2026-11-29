// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Library tab's "Imported captures and responses" section
// (docs/user/tone-library.md): the shared tone library over
// ui_tone_match::SharedShelf, as QML reads it. Import... and a drop take
// several files and folders with the licence and origin the operator gives;
// the lists follow the search box; rename, remove (asked first when the
// session uses the item) and re-link of a lost file. What a refusal says is
// the store's own text, shown per file under the buttons until dismissed,
// never a passing status line.
#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <functional>
#include <set>
#include <string>

#include "sonora/ui_tone_match/shared_shelf.h"

namespace sonora::ui {

class ToneShelfController : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QString folder READ folder NOTIFY changed)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY changed)
    Q_PROPERTY(QVariantList captures READ captures NOTIFY changed)
    Q_PROPERTY(QVariantList responses READ responses NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QVariantList lines READ lines NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
    Q_PROPERTY(QVariantMap confirm READ confirm NOTIFY changed)

public:
    // `in_use`: the sha256 of every file the open session's inserts name.
    explicit ToneShelfController(std::function<std::set<std::string>()> in_use, QObject* parent = nullptr);

    // Tests and SONORA_TONE_LIBRARY_DIR aside, the user's own folder.
    void setRoot(const std::string& root);

    bool available() const { return shelf_.available(); }
    QString folder() const { return QString::fromStdString(shelf_.root()); }
    QString query() const { return query_; }
    QVariantList captures() const { return captures_; }
    QVariantList responses() const { return responses_; }
    QString summary() const { return summary_; }
    QVariantList lines() const { return lines_; }
    QString notice() const { return notice_; }
    // {sha256, text} while a removal waits for the operator's answer.
    QVariantMap confirm() const { return confirm_; }

    void setQuery(const QString& q);
    Q_INVOKABLE void refresh();
    // File and folder URLs or paths, as a dialog or a drop gives them.
    // `licence`: own | cc | mit | other | unknown.
    Q_INVOKABLE void importUrls(const QVariantList& urls, const QString& licence, const QString& licenceText,
                                const QString& origin);
    Q_INVOKABLE bool rename(const QString& sha, const QString& name);
    Q_INVOKABLE void remove(const QString& sha);
    Q_INVOKABLE void confirmRemove();
    Q_INVOKABLE void cancelRemove();
    Q_INVOKABLE void relink(const QString& sha, const QString& url);
    Q_INVOKABLE void dismiss();

signals:
    void changed();

private:
    void do_remove(const std::string& sha, bool confirmed);
    void show(const ui_tone_match::ShelfImportReport& report);

    std::function<std::set<std::string>()> in_use_;
    ui_tone_match::SharedShelf shelf_;
    QString query_, summary_, notice_;
    QVariantList captures_, responses_, lines_;
    QVariantMap confirm_;
};

}  // namespace sonora::ui
