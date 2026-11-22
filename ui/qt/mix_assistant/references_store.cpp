// SPDX-License-Identifier: GPL-3.0-or-later
#include "references_store.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace sonora::ui {
namespace {

const QString kFormat = QStringLiteral("sonora.references/1");

class JsonReferencesStore final : public ReferencesStore {
public:
    explicit JsonReferencesStore(QString path) : path_(std::move(path)) {}

    bool put(const OriginNote& n, std::string& error) override {
        QJsonArray entries;
        if (!read(entries, error)) return false;
        drop(entries, n.report_sha256);
        QJsonObject origin;
        origin.insert(QStringLiteral("kind"), QStringLiteral("online"));
        origin.insert(QStringLiteral("url"), QString::fromStdString(n.url));
        origin.insert(QStringLiteral("fetched_at"), QString::fromStdString(n.fetched_at));
        origin.insert(QStringLiteral("tool"), QString::fromStdString(n.tool));
        QJsonObject entry;
        entry.insert(QStringLiteral("sha256"), QString::fromStdString(n.report_sha256));
        entry.insert(QStringLiteral("origin"), origin);
        entries.push_back(entry);
        return write(entries, error);
    }

    bool remove(const std::string& sha, std::string& error) override {
        QJsonArray entries;
        if (!read(entries, error)) return false;
        drop(entries, sha);
        return write(entries, error);
    }

    std::vector<OriginNote> list() const override {
        std::vector<OriginNote> out;
        QJsonArray entries;
        std::string ignored;
        if (!read(entries, ignored)) return out;
        for (const QJsonValue& v : entries) {
            const QJsonObject e = v.toObject();
            const QJsonObject o = e.value(QStringLiteral("origin")).toObject();
            if (o.value(QStringLiteral("kind")).toString() != QLatin1String("online")) continue;
            out.push_back({e.value(QStringLiteral("sha256")).toString().toStdString(),
                           o.value(QStringLiteral("url")).toString().toStdString(),
                           o.value(QStringLiteral("fetched_at")).toString().toStdString(),
                           o.value(QStringLiteral("tool")).toString().toStdString()});
        }
        return out;
    }

private:
    static void drop(QJsonArray& entries, const std::string& sha) {
        for (int i = entries.size() - 1; i >= 0; --i)
            if (entries.at(i).toObject().value(QStringLiteral("sha256")).toString().toStdString() == sha)
                entries.removeAt(i);
    }

    // A missing file is an empty library. A file that is not this format is
    // refused, never overwritten: it is the owner's.
    bool read(QJsonArray& entries, std::string& error) const {
        QFile f(path_);
        if (!f.exists()) return true;
        if (!f.open(QIODevice::ReadOnly)) {
            error = "references.json cannot be read";
            return false;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        if (!doc.isObject() || doc.object().value(QStringLiteral("format")).toString() != kFormat) {
            error = "references.json is not in the format this version writes";
            return false;
        }
        entries = doc.object().value(QStringLiteral("entries")).toArray();
        return true;
    }

    bool write(const QJsonArray& entries, std::string& error) const {
        QDir().mkpath(QFileInfo(path_).absolutePath());
        QJsonObject root;
        root.insert(QStringLiteral("format"), kFormat);
        root.insert(QStringLiteral("entries"), entries);
        QSaveFile f(path_);
        if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(root).toJson()) < 0 || !f.commit()) {
            error = "references.json cannot be written";
            return false;
        }
        return true;
    }

    QString path_;
};

}  // namespace

std::unique_ptr<ReferencesStore> make_json_references_store(const std::string& path) {
    return std::make_unique<JsonReferencesStore>(QString::fromStdString(path));
}

}  // namespace sonora::ui
