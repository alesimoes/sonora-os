// SPDX-License-Identifier: GPL-3.0-or-later
#include "notification_feed.h"

#include <QClipboard>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QVariantMap>

#include <algorithm>
#include <memory>

namespace sonora::ui {

namespace {

template <typename T>
void newest_first(std::vector<T*>& v) {
    std::stable_sort(v.begin(), v.end(), [](const T* a, const T* b) { return a->stamp > b->stamp; });
}

}  // namespace

NotificationFeed::NotificationFeed(QObject* parent) : QObject(parent) {
    auto timer = std::make_shared<QElapsedTimer>();
    timer->start();
    clock_ = [timer] { return timer->elapsed(); };
}

qint64 NotificationFeed::now() const { return clock_ ? clock_() : 0; }

// Arrivals within one millisecond still keep their order.
qint64 NotificationFeed::nextStamp(qint64 t) { return t * 1024 + (seq_++ % 1024); }

NotificationFeed::Entry* NotificationFeed::findActive(const QString& key, const QString& text,
                                                      int severity) {
    for (Entry& e : entries_)
        if (e.active && e.key == key && e.text == text && e.severity == severity) return &e;
    return nullptr;
}

void NotificationFeed::trimRecent() {
    int recent = 0;
    for (const Entry& e : entries_) recent += e.active ? 0 : 1;
    // entries_ is in arrival order: the oldest recent ones go first.
    for (auto it = entries_.begin(); recent > kRecentMax && it != entries_.end();) {
        if (!it->active) {
            it = entries_.erase(it);
            --recent;
        } else {
            ++it;
        }
    }
}

void NotificationFeed::post(const QString& text, int severity) {
    if (text.isEmpty()) return;
    const qint64 t = now();
    if (Entry* e = findActive(QString(), text, severity)) {
        ++e->count;
        e->stamp = nextStamp(t);
        if (severity == Info) e->expires_ms = t + kInfoMs;
    } else {
        Entry n;
        n.id = next_id_++;
        n.text = text;
        n.severity = severity;
        n.stamp = nextStamp(t);
        n.expires_ms = severity == Info ? t + kInfoMs : 0;
        entries_.push_back(n);
    }
    emit changed();
}

void NotificationFeed::setSource(const QString& key, const QStringList& texts, int severity,
                                 bool ownToast) {
    auto src = std::find_if(sources_.begin(), sources_.end(),
                            [&](const auto& s) { return s.first == key; });
    if (src == sources_.end()) {
        sources_.emplace_back(key, QStringList());
        src = sources_.end() - 1;
    }
    src->second = texts;
    for (Entry& e : entries_) {
        if (!e.active || e.key != key) continue;
        const int n = static_cast<int>(texts.count(e.text));
        if (n == 0 || e.severity != severity) {
            e.active = false;  // gone from its owner: recent, with its last count
        } else {
            e.count = n;
        }
    }
    const qint64 t = now();
    for (const QString& text : texts) {
        if (text.isEmpty() || findActive(key, text, severity)) continue;
        Entry n;
        n.id = next_id_++;
        n.key = key;
        n.text = text;
        n.severity = severity;
        n.count = static_cast<int>(texts.count(text));
        n.own_toast = ownToast;
        n.stamp = nextStamp(t);
        entries_.push_back(n);
    }
    trimRecent();
    emit changed();
}

void NotificationFeed::dismiss(int id) {
    auto it = std::find_if(entries_.begin(), entries_.end(),
                           [id](const Entry& e) { return e.id == id && e.active; });
    if (it == entries_.end()) return;
    if (it->key.isEmpty()) {
        it->active = false;
        it->expires_ms = 0;
        trimRecent();
        emit changed();
        return;
    }
    const QString key = it->key;
    const QString text = it->text;
    auto src = std::find_if(sources_.begin(), sources_.end(),
                            [&](const auto& s) { return s.first == key; });
    if (src == sources_.end()) return;
    // A copy: the owner answers each request with setSource, which replaces
    // the list. Last first, so the earlier indices still point where they did.
    const QStringList texts = src->second;
    for (int i = static_cast<int>(texts.size()) - 1; i >= 0; --i)
        if (texts[i] == text) emit dismissRequested(key, i);
}

void NotificationFeed::dismissAll() {
    std::vector<int> ids;
    for (const Entry& e : entries_)
        if (e.active) ids.push_back(e.id);
    for (int id : ids) dismiss(id);
}

void NotificationFeed::clearRecent() {
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [](const Entry& e) { return !e.active; }),
                   entries_.end());
    emit changed();
}

void NotificationFeed::tick() {
    const qint64 t = now();
    bool any = false;
    for (Entry& e : entries_) {
        if (e.active && e.expires_ms > 0 && t >= e.expires_ms) {
            e.active = false;
            e.expires_ms = 0;
            any = true;
        }
    }
    if (!any) return;
    trimRecent();
    emit changed();
}

void NotificationFeed::copy(int id) const {
    if (!qobject_cast<QGuiApplication*>(QCoreApplication::instance())) return;
    for (const Entry& e : entries_)
        if (e.id == id) QGuiApplication::clipboard()->setText(e.text);
}

void NotificationFeed::reset() {
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [](const Entry& e) { return !e.active || e.key.isEmpty(); }),
                   entries_.end());
    emit changed();
}

void NotificationFeed::setToastLimit(int n) {
    n = std::max(0, n);
    if (n == toast_limit_) return;
    toast_limit_ = n;
    emit changed();
}

QVariantMap NotificationFeed::toMap(const Entry& e) {
    QVariantMap m;
    m.insert(QStringLiteral("id"), e.id);
    m.insert(QStringLiteral("key"), e.key);
    m.insert(QStringLiteral("text"), e.text);
    m.insert(QStringLiteral("severity"), e.severity);
    m.insert(QStringLiteral("count"), e.count);
    m.insert(QStringLiteral("active"), e.active);
    m.insert(QStringLiteral("transient"), e.expires_ms > 0);
    return m;
}

QVariantList NotificationFeed::toasts() const {
    std::vector<const Entry*> v;
    for (const Entry& e : entries_)
        if (e.active && !e.own_toast) v.push_back(&e);
    newest_first(v);
    QVariantList out;
    for (const Entry* e : v) {
        if (out.size() >= toast_limit_) break;
        out << toMap(*e);
    }
    return out;
}

QVariantList NotificationFeed::entries() const {
    std::vector<const Entry*> live, gone;
    for (const Entry& e : entries_) (e.active ? live : gone).push_back(&e);
    newest_first(live);
    newest_first(gone);
    QVariantList out;
    for (const Entry* e : live) out << toMap(*e);
    for (const Entry* e : gone) out << toMap(*e);
    return out;
}

int NotificationFeed::heldCount() const {
    int n = 0;
    for (const Entry& e : entries_) n += (e.active && e.severity != Info) ? 1 : 0;
    return n;
}

int NotificationFeed::worst() const {
    int w = -1;
    for (const Entry& e : entries_)
        if (e.active) w = std::max(w, e.severity);
    return w;
}

}  // namespace sonora::ui
