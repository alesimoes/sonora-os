// SPDX-License-Identifier: GPL-3.0-or-later
#include "interfaces_model.h"

#include <QVariantMap>

#include "interface_text.h"

namespace sonora::ui {

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

}  // namespace

void InterfacesModel::set_link(Send send, Capability available, Rate rate, TrackName name) {
    send_ = std::move(send);
    available_ = std::move(available);
    rate_ = std::move(rate);
    track_name_ = std::move(name);
    emit changed();
}

void InterfacesModel::setOpen(bool on) {
    if (on == open_) return;
    open_ = on;
    emit changed();
}

void InterfacesModel::on_report(const api::DeviceSetReport& report) {
    report_ = report;
    reported_ = true;
    // The engine holds the last command's refusal until one works.
    refusal_ = q(report.refused);
    // A unit that is back is no longer skipped: its tracks bind again, and a
    // later loss of it asks again.
    for (auto it = skipped_.begin(); it != skipped_.end();) {
        bool still_missing = false;
        for (const api::UnassignedTracks& u : report_.unassigned) still_missing |= u.unit_key == *it;
        it = still_missing ? std::next(it) : skipped_.erase(it);
    }
    recompute_pending();
    emit changed();
}

void InterfacesModel::set_live(std::vector<api::InterfaceFields> live) {
    // Read at the tick: only a change is announced.
    auto same = [](const api::InterfaceFields& a, const api::InterfaceFields& b) {
        return a.display_index == b.display_index && a.lock == b.lock && a.master == b.master &&
               a.ratio_ppb == b.ratio_ppb && a.xruns == b.xruns && a.in_latency == b.in_latency &&
               a.out_latency == b.out_latency && a.domain_latency == b.domain_latency &&
               a.latency_measured == b.latency_measured;
    };
    if (live.size() == live_.size()) {
        bool equal = true;
        for (std::size_t i = 0; i < live.size() && equal; ++i) equal = same(live[i], live_[i]);
        if (equal) return;
    }
    live_ = std::move(live);
    emit changed();
}

void InterfacesModel::on_session_opened() {
    skipped_.clear();
    dismissed_.clear();
    pending_.clear();
    emit changed();
}

void InterfacesModel::reset() {
    report_ = api::DeviceSetReport{};
    live_.clear();
    reported_ = false;
    refusal_.clear();
    skipped_.clear();
    dismissed_.clear();
    pending_.clear();
    emit changed();
}

void InterfacesModel::recompute_pending() {
    pending_.clear();
    for (std::size_t i = 0; i < report_.unassigned.size(); ++i) {
        if (skipped_.count(report_.unassigned[i].unit_key) == 0) pending_.push_back(i);
    }
}

const api::InterfaceFields* InterfacesModel::live_of(uint32_t index) const {
    for (const api::InterfaceFields& f : live_) {
        if (f.display_index == index) return &f;
    }
    return nullptr;
}

bool InterfacesModel::send(const char* command, const std::string& unit_key, const char* what) {
    if (!available() || !send_) {
        refusal_ = QStringLiteral("This engine runs one audio interface; it cannot %1.").arg(QLatin1String(what));
        emit changed();
        return false;
    }
    if (send_(command, unit_key) == 0) {
        refusal_ = QStringLiteral("The engine could not be asked to %1.").arg(QLatin1String(what));
        emit changed();
        return false;
    }
    return true;
}

bool InterfacesModel::refresh() {
    return send(api::kCommandListDevices, std::string(), "list its audio interfaces");
}

bool InterfacesModel::setMaster(const QString& unit_key) {
    // The choice is the operator's next one: the old refusal goes.
    refusal_.clear();
    return send(api::kCommandSetMasterDevice, unit_key.toStdString(), "change the clock master");
}

bool InterfacesModel::measure(const QString& unit_key) {
    refusal_.clear();
    return send(api::kCommandMeasureDeviceLatency, unit_key.toStdString(), "measure an interface's latency");
}

void InterfacesModel::skip() {
    for (std::size_t i : pending_) skipped_.insert(report_.unassigned[i].unit_key);
    recompute_pending();
    emit changed();
}

void InterfacesModel::stop() {
    const QString why = missingText();
    skipped_.clear();
    pending_.clear();
    emit changed();
    emit openCancelled(why);
}

void InterfacesModel::dismissLost(int index) {
    const std::vector<std::size_t> shown = shown_losses();
    if (index < 0 || index >= static_cast<int>(shown.size())) return;
    const api::InterfaceLoss& l = report_.lost[shown[static_cast<std::size_t>(index)]];
    dismissed_.insert({l.display_index, l.frame});
    emit changed();
}

void InterfacesModel::dismissRefusal() {
    if (refusal_.isEmpty()) return;
    refusal_.clear();
    emit changed();
}

std::vector<std::size_t> InterfacesModel::shown_losses() const {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < report_.lost.size(); ++i) {
        const api::InterfaceLoss& l = report_.lost[i];
        if (dismissed_.count({l.display_index, l.frame}) == 0) out.push_back(i);
    }
    return out;
}

QStringList InterfacesModel::lostBanners() const {
    QStringList out;
    const uint32_t rate = rate_ ? rate_() : 0;
    for (std::size_t i : shown_losses()) out << q(lost_text(report_.lost[i], rate));
    // A 101 engine sends the loss only as text in `refused`; it is already
    // held there, so nothing is added.
    return out;
}

QVariantList InterfacesModel::rows() const {
    QVariantList out;
    const uint32_t rate = rate_ ? rate_() : 0;
    for (const api::InterfaceInfo& info : report_.interfaces) {
        bool lost = false;
        for (const api::InterfaceLoss& l : report_.lost) lost |= l.display_index == info.display_index;
        const api::InterfaceFields* live = live_of(info.display_index);
        const InterfaceState st = resolve_state(info, live, lost);
        QVariantMap m;
        m.insert(QStringLiteral("unitKey"), q(info.unit_key));
        m.insert(QStringLiteral("number"), info.display_index);
        m.insert(QStringLiteral("name"), q(interface_name(info.display_index)));
        m.insert(QStringLiteral("channels"), QStringLiteral("%1 in / %2 out").arg(info.in_channels).arg(info.out_channels));
        m.insert(QStringLiteral("state"), QLatin1String(interface_state_key(st)));
        m.insert(QStringLiteral("stateText"), q(interface_state_text(st)));
        m.insert(QStringLiteral("master"), st == InterfaceState::Master);
        m.insert(QStringLiteral("canMaster"), st != InterfaceState::Master && st != InterfaceState::Lost && available());
        const uint32_t in = live != nullptr ? live->in_latency : info.in_latency;
        const uint32_t outl = live != nullptr ? live->out_latency : info.out_latency;
        const bool measured = live != nullptr ? live->latency_measured : info.latency_measured;
        m.insert(QStringLiteral("latency"), QStringLiteral("in %1; out %2")
                                                .arg(q(frames_text(in, rate)), q(frames_text(outl, rate))));
        // The panel says whose number it is: a driver's report is not a measurement.
        m.insert(QStringLiteral("latencyKind"), measured ? QStringLiteral("measured") : QStringLiteral("driver's report"));
        const bool follower = st != InterfaceState::Master;
        m.insert(QStringLiteral("drift"),
                 !follower ? QString() : live != nullptr ? q(drift_text(live->ratio_ppb)) : QStringLiteral("-"));
        m.insert(QStringLiteral("xruns"), live != nullptr ? QString::number(live->xruns) : QStringLiteral("-"));
        out << m;
    }
    return out;
}

QString InterfacesModel::masterName() const {
    for (const api::InterfaceInfo& i : report_.interfaces) {
        if (i.master) return q(interface_name(i.display_index));
    }
    return QString();
}

QString InterfacesModel::armHint() const {
    return q(arm_hint(report_.interfaces, live_));
}

QVariantList InterfacesModel::unassigned() const {
    QVariantList out;
    for (std::size_t i = 0; i < report_.unassigned.size(); ++i) {
        const api::UnassignedTracks& u = report_.unassigned[i];
        QStringList names;
        for (uint64_t id : u.tracks) {
            const QString n = track_name_ ? track_name_(id) : QString();
            names << (n.isEmpty() ? QStringLiteral("Track %1").arg(id) : n);
        }
        QVariantMap m;
        m.insert(QStringLiteral("label"), q(unassigned_label(u, i)));
        m.insert(QStringLiteral("reason"), q(unassigned_reason(u, i)));
        m.insert(QStringLiteral("tracks"), names);
        out << m;
    }
    return out;
}

QString InterfacesModel::missingText() const {
    if (pending_.empty()) return QString();
    QStringList parts;
    for (std::size_t i : pending_) {
        const api::UnassignedTracks& u = report_.unassigned[i];
        parts << QStringLiteral("%1 (%2 track%3)")
                     .arg(q(unassigned_label(u, i))).arg(u.tracks.size()).arg(u.tracks.size() == 1 ? "" : "s");
    }
    return QStringLiteral("This session uses an interface that is not connected: ") + parts.join(QStringLiteral(", ")) +
           QStringLiteral(". Skip opens it with those tracks set to input none, and they bind again when the interface returns. "
                          "Stop does not open the session.");
}

QVariantList InterfacesModel::inputGroups(int total) const {
    QVariantList out;
    const std::vector<IoRange> ranges = io_ranges(report_.interfaces, true);
    uint32_t sum = 0;
    for (const IoRange& r : ranges) sum += r.count;
    // One interface, none known, or counts that do not match the engine's
    // list: no headings rather than headings that may mislabel an input.
    if (ranges.size() < 2 || static_cast<int>(sum) != total) {
        out << QVariantMap{{QStringLiteral("name"), QString()}, {QStringLiteral("first"), 0}, {QStringLiteral("count"), total}};
        return out;
    }
    for (const IoRange& r : ranges) {
        if (r.count == 0) continue;
        out << QVariantMap{{QStringLiteral("name"), q(interface_name(r.display_index))},
                           {QStringLiteral("first"), r.first},
                           {QStringLiteral("count"), r.count}};
    }
    return out;
}

QString InterfacesModel::outputInterface(int first) const {
    const std::vector<IoRange> ranges = io_ranges(report_.interfaces, false);
    if (ranges.size() < 2 || first < 0) return QString();
    const uint32_t owner = io_owner(ranges, static_cast<uint32_t>(first));
    return owner == 0 ? QString() : q(interface_name(owner));
}

}  // namespace sonora::ui
