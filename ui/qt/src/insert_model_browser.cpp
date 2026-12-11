// SPDX-License-Identifier: GPL-3.0-or-later
//
// InsertModel's plug-in chooser: the categories, the list a search leaves,
// which formats it shows, and the choice.
#include "insert_model.h"

#include <QLocale>
#include <algorithm>
#include <chrono>

#include "band_view.h"
#include "insert_model_detail.h"
#include "insert_panel_lists.h"
#include "pdc_text.h"
#include "plugin_faceplate.h"
#include "plugin_groups.h"
#include "session_model.h"

namespace sonora::ui {

using namespace model;

QStringList InsertModel::categories() const {
    QStringList out;
    for (const std::string& c : ctl_.categories(browser_track_, show_all_formats_)) out << q(c);
    return out;
}

void InsertModel::setShowAllFormats(bool on) {
    if (on == show_all_formats_) return;
    show_all_formats_ = on;
    emit browserChanged();
}

QVariantList InsertModel::browse(const QString& category, const QString& search) const {
    QVariantList out;
    for (const int i : ctl_.browse(category.toStdString(), search.toStdString(), browser_track_,
                              show_all_formats_)) {
        const api::PluginInfo& p = ctl_.plugins()[static_cast<std::size_t>(i)];
        QVariantMap m;
        m.insert(QStringLiteral("index"), i);
        m.insert(QStringLiteral("name"), q(p.name));
        m.insert(QStringLiteral("vendor"), q(p.vendor));
        m.insert(QStringLiteral("format"), QString::fromLatin1(format_name(p.format)));
        m.insert(QStringLiteral("channels"), channels_name(p.inputs));
        // ADR-0367: on a mono track this one makes the track stereo.
        m.insert(QStringLiteral("widens"), p.widen && ctl_.track_channels(browser_track_) == 1);
        m.insert(QStringLiteral("host"), runs_under(p.bridge));
        QStringList cats;
        for (const std::string& c : p.categories) {
            if (c != "Fx") cats << q(c);
        }
        m.insert(QStringLiteral("category"), cats.join(QStringLiteral(" / ")));
        m.insert(QStringLiteral("group"), q(group_of(p)));
        m.insert(QStringLiteral("refusal"), q(ctl_.refusal(i, browser_track_)));
        out << m;
    }
    return out;
}

QVariantList InsertModel::hiddenIndexes(const QString& category, const QString& search) const {
    QVariantList out;
    if (show_all_formats_) return out;
    for (const int i : ctl_.hidden(category.toStdString(), search.toStdString(), browser_track_)) {
        out << i;
    }
    return out;
}

QString InsertModel::browserTitle() const {
    if (browser_track_ < 0) return {};
    const QString track = q(ctl_.strip_name(browser_track_));
    return QStringLiteral("%1 · Insert %2%3")
        .arg(track, q(slot_letter(browser_slot_)),
             browser_replaces_ ? QStringLiteral(" · replace") : QString());
}

void InsertModel::openBrowser(int track, int slot) {
    if (track < 0 || track >= ctl_.strip_count() || slot < 0 ||
        slot >= static_cast<int>(kInsertSlots)) {
        return;
    }
    browser_track_ = track;
    browser_slot_ = slot;
    ctl_.set_browse_slot(slot);
    browser_replaces_ = ctl_.slot(track, slot).present;
    show_all_formats_ = false;
    emit browserChanged();
}

void InsertModel::closeBrowser() {
    if (browser_track_ < 0) return;
    browser_track_ = browser_slot_ = -1;
    ctl_.set_browse_slot(-1);
    browser_replaces_ = false;
    show_all_formats_ = false;
    emit browserChanged();
}

bool InsertModel::choose(int index) {
    if (browser_track_ < 0) return false;
    std::string why;
    const bool ok = browser_replaces_ ? ctl_.replace(browser_track_, browser_slot_, index, why)
                                      : ctl_.add(browser_track_, browser_slot_, index, why);
    report(ok, why);
    if (ok) closeBrowser();
    return ok;
}

// --- the parameter panel ---

}  // namespace sonora::ui
