// SPDX-License-Identifier: GPL-3.0-or-later
#include "tone_shelf_controller.h"

#include <QUrl>
#include <utility>
#include <vector>

namespace sonora::ui {

using ui_tone_match::ShelfImportLine;
using ui_tone_match::ShelfImportReport;
using ui_tone_match::ShelfRemove;
using ui_tone_match::ShelfRow;

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

// A dialog and a drop give file:// URLs; a test gives a path.
std::string local_path(const QString& url_or_path) {
    const QUrl u(url_or_path);
    return (u.isLocalFile() ? u.toLocalFile() : url_or_path).toStdString();
}

QVariantList rows_map(const std::vector<ShelfRow>& rows) {
    QVariantList out;
    for (const ShelfRow& r : rows) {
        QVariantMap m;
        m["sha256"] = q(r.sha256);
        m["kind"] = q(r.kind);
        m["name"] = q(r.name);
        m["detail"] = q(r.detail);
        m["licence"] = q(r.licence);
        m["origin"] = q(r.origin);
        m["present"] = r.present;
        m["inUse"] = r.in_use;
        out.push_back(m);
    }
    return out;
}

QVariantMap line_map(const ShelfImportLine& l) {
    QVariantMap m;
    m["file"] = q(l.file);
    m["ok"] = l.ok;
    m["text"] = q(l.text);
    return m;
}

}  // namespace

ToneShelfController::ToneShelfController(std::function<std::set<std::string>()> in_use, QObject* parent)
    : QObject(parent), in_use_(std::move(in_use)) {}

void ToneShelfController::setRoot(const std::string& root) {
    shelf_ = ui_tone_match::SharedShelf(root);
    refresh();
}

void ToneShelfController::setQuery(const QString& query) {
    if (query == query_) return;
    query_ = query;
    refresh();
}

void ToneShelfController::refresh() {
    const std::set<std::string> used = in_use_ ? in_use_() : std::set<std::string>();
    const std::string query = query_.toStdString();
    captures_ = rows_map(shelf_.rows(ampcab::LibraryKind::Nam, query, used));
    responses_ = rows_map(shelf_.rows(ampcab::LibraryKind::Ir, query, used));
    emit changed();
}

void ToneShelfController::show(const ShelfImportReport& report) {
    summary_ = q(report.summary);
    lines_.clear();
    for (const ShelfImportLine& l : report.lines) lines_.push_back(line_map(l));
}

void ToneShelfController::importUrls(const QVariantList& urls, const QString& licence, const QString& licence_text,
                                     const QString& origin) {
    std::vector<std::string> paths;
    for (const QVariant& u : urls) {
        const std::string p = local_path(u.toString());
        if (!p.empty()) paths.push_back(p);
    }
    ampcab::ImportInfo info;
    // A licence this build does not know stays unknown, never promoted.
    if (!ampcab::parse_licence(licence.toStdString(), info.licence)) info.licence = ampcab::LibraryLicence::Unknown;
    info.licence_text = licence_text.trimmed().toStdString();
    info.origin = origin.trimmed().toStdString();
    notice_.clear();
    show(shelf_.import_paths(paths, info));
    refresh();
}

bool ToneShelfController::rename(const QString& sha, const QString& name) {
    std::string why;
    const bool ok = shelf_.rename(sha.toStdString(), name.trimmed().toStdString(), why);
    notice_ = ok ? QString() : q(why);
    refresh();
    return ok;
}

void ToneShelfController::do_remove(const std::string& sha, bool confirmed) {
    std::string text;
    const std::set<std::string> used = in_use_ ? in_use_() : std::set<std::string>();
    confirm_.clear();
    notice_.clear();
    switch (shelf_.remove(sha, used, confirmed, text)) {
    case ShelfRemove::Removed: break;
    case ShelfRemove::NeedsConfirm:
        confirm_["sha256"] = q(sha);
        confirm_["text"] = q(text);
        break;
    case ShelfRemove::Refused: notice_ = q(text); break;
    }
    refresh();
}

void ToneShelfController::remove(const QString& sha) { do_remove(sha.toStdString(), false); }

void ToneShelfController::confirmRemove() {
    if (confirm_.isEmpty()) return;
    do_remove(confirm_.value("sha256").toString().toStdString(), true);
}

void ToneShelfController::cancelRemove() {
    confirm_.clear();
    emit changed();
}

void ToneShelfController::relink(const QString& sha, const QString& url) {
    ShelfImportReport one;
    one.lines.push_back(shelf_.relink(sha.toStdString(), local_path(url)));
    one.summary = one.lines.front().ok ? "Re-linked." : "Not re-linked: the file is not that item.";
    notice_.clear();
    show(one);
    refresh();
}

void ToneShelfController::dismiss() {
    summary_.clear();
    lines_.clear();
    notice_.clear();
    emit changed();
}

}  // namespace sonora::ui
