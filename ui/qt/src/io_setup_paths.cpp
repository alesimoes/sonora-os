// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Output page of Setup > I/O Setup: output paths (ADR-0060), the aux
// buses that play on a pair of the device's outputs. See io_setup_model.h.
#include <QVariantMap>
#include <array>

#include "io_setup_model.h"
#include "session_model.h"
#include "sonora/model/operations.h"
#include "sonora/model/routing_ops.h"
#include "timeline_document.h"

namespace sonora::ui {

using namespace model;

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

std::string trimmed(const std::string& name) {
    std::string n = name;
    while (!n.empty() && n.back() == ' ') n.pop_back();
    while (!n.empty() && n.front() == ' ') n.erase(n.begin());
    return n;
}

}  // namespace

QString IoSetupModel::pairText(int first, int width) const {
    const QString left = q(names_.name(IoSide::Output, static_cast<std::size_t>(first)));
    if (width == 1) return left;
    const auto f = static_cast<std::size_t>(first);
    // Unrenamed outputs read as the number pair, "Out 3-4", as the Out chooser does.
    if (!names_.renamed(IoSide::Output, f) && !names_.renamed(IoSide::Output, f + 1)) {
        return QStringLiteral("Out %1-%2").arg(first + 1).arg(first + 2);
    }
    return left + QStringLiteral(" + ") + q(names_.name(IoSide::Output, static_cast<std::size_t>(first + 1)));
}

QVariantList IoSetupModel::buildBuses() const {
    const Snapshot& s = doc_.snapshot();
    QVariantList out;
    int number = 1;
    for (const Bus& b : s.edit->buses) {
        if (b.hardware != kNoHardwareOut || b.implicit) continue;
        int strips = 0;
        for (const auto& t : s.edit->tracks) strips += t->output == b.id ? 1 : 0;
        for (const Bus& other : s.edit->buses) strips += other.output == b.id ? 1 : 0;
        QVariantMap m;
        m[QStringLiteral("number")] = number++;
        m[QStringLiteral("name")] = q(b.name);
        m[QStringLiteral("strips")] = strips;
        out << m;
    }
    return out;
}

void IoSetupModel::buildPaths(QVariantList& paths, QVariantList& pairs) const {
    const Snapshot& s = doc_.snapshot();
    const std::array<std::uint16_t, 2>& master = s.mix.bus.outputs;

    int row = 0;
    for (const Bus& b : s.edit->buses) {
        if (b.hardware == kNoHardwareOut || b.implicit) continue;
        int strips = 0;
        for (const auto& t : s.edit->tracks) strips += t->output == b.id ? 1 : 0;
        for (const Bus& other : s.edit->buses) strips += other.output == b.id ? 1 : 0;
        const int first = b.hardware;
        QVariantMap m;
        m[QStringLiteral("row")] = row++;
        m[QStringLiteral("name")] = q(b.name);
        const int width = b.hardware_width;
        m[QStringLiteral("pair")] = first;
        m[QStringLiteral("width")] = width;
        m[QStringLiteral("widthText")] = width == 1 ? QStringLiteral("Mono") : QStringLiteral("Stereo");
        m[QStringLiteral("strips")] = strips;
        const bool there = output_count_ > 0 && first + width <= output_count_;
        m[QStringLiteral("connected")] = there;
        m[QStringLiteral("pairText")] =
            there ? pairText(first, width)
                  : width == 1 ? QStringLiteral("output %1").arg(first + 1)
                               : QStringLiteral("outputs %1-%2").arg(first + 1).arg(first + 2);
        m[QStringLiteral("note")] =
            there ? QString()
                  : output_count_ <= 0
                        ? QStringLiteral("not known: the engine is not answering")
                        : QStringLiteral("not connected: the interface has %1 output%2")
                              .arg(output_count_)
                              .arg(output_count_ == 1 ? QString() : QStringLiteral("s"));
        paths << m;
    }

    // Every start a path of either width may take. Paths and the Master may
    // share outputs (the engine adds them, ADR-0273), so `by` only informs.
    for (int width = 1; width <= 2; ++width) {
        for (int first = 0; first + width <= output_count_; ++first) {
            QStringList by;
            for (int c = first; c < first + width; ++c) {
                if (c == master[0] || c == master[1]) {
                    by << QStringLiteral("Master");
                    break;
                }
            }
            for (const Bus& b : s.edit->buses) {
                if (b.hardware == kNoHardwareOut || b.implicit) continue;
                if (b.hardware < first + width && first < b.hardware + b.hardware_width) by << q(b.name);
            }
            QVariantMap m;
            m[QStringLiteral("pair")] = first;
            m[QStringLiteral("width")] = width;
            m[QStringLiteral("text")] = pairText(first, width);
            m[QStringLiteral("taken")] = false;
            m[QStringLiteral("by")] = by.join(QStringLiteral(", "));
            pairs << m;
        }
    }
}

const Bus* IoSetupModel::pathAt(int row, std::string& why) const {
    int at = 0;
    for (const Bus& b : doc_.snapshot().edit->buses) {
        if (b.hardware == kNoHardwareOut || b.implicit) continue;
        if (at++ == row) return &b;
    }
    why = "that output path is gone";
    return nullptr;
}

bool IoSetupModel::pairProblem(int first, int width, std::string& why) const {
    if (output_count_ <= 0) {
        why = "the engine is not answering, so which outputs this interface has is not known";
        return true;
    }
    if (width < 1 || width > 2) {
        why = "an output path is 1 or 2 outputs wide";
        return true;
    }
    if (first < 0 || first + width > output_count_) {
        why = "there is no " + std::string(width == 1 ? "output " : "pair of outputs starting at output ") +
              std::to_string(first + 1) + "; the interface has " + std::to_string(output_count_);
        return true;
    }
    return false;
}

bool IoSetupModel::makePath(const std::string& raw, int pair, int width, std::string& why) {
    refresh();
    if (pairProblem(pair, width, why)) return false;
    std::string name = trimmed(raw);
    if (name.empty()) name = implicit_path_name(static_cast<std::uint16_t>(pair), static_cast<std::uint8_t>(width));
    Compound c;
    c.label = "New Output Path";
    AddBus bus;
    bus.bus = doc_.reserve_id();
    bus.name = name;
    c.ops.push_back(bus);
    c.ops.push_back(SetBusPath{bus.bus, name, static_cast<std::uint16_t>(pair),
                               static_cast<std::uint8_t>(width)});
    const bool ok = doc_.submit(c, why);
    session_.reportEdit(ok, why);
    refresh();
    return ok;
}

bool IoSetupModel::movePath(int row, int pair, std::string& why) {
    refresh();
    const Bus* b = pathAt(row, why);
    if (b == nullptr || pairProblem(pair, b->hardware_width, why)) return false;
    if (b->hardware == pair) return true;
    const bool ok = doc_.submit(SetBusPath{b->id, b->name, static_cast<std::uint16_t>(pair),
                                           b->hardware_width}, why);
    session_.reportEdit(ok, why);
    refresh();
    return ok;
}

bool IoSetupModel::namePath(int row, const std::string& raw, std::string& why) {
    refresh();
    const Bus* b = pathAt(row, why);
    if (b == nullptr) return false;
    const std::string name = trimmed(raw);
    if (name.empty()) {
        why = "an output path needs a name";
        return false;
    }
    for (const Bus& other : doc_.snapshot().edit->buses) {
        if (other.id != b->id && other.name == name) {
            why = "a bus is already called \"" + name + "\"";
            return false;
        }
    }
    if (name == b->name) return true;
    const bool ok = doc_.submit(SetBusPath{b->id, name, b->hardware, b->hardware_width}, why);
    session_.reportEdit(ok, why);
    refresh();
    return ok;
}

bool IoSetupModel::dropPath(int row, std::string& why) {
    refresh();
    const Bus* b = pathAt(row, why);
    if (b == nullptr) return false;
    const EditState& e = *doc_.snapshot().edit;
    const Id id = b->id;
    Compound c;
    c.label = "Remove Output Path";
    // A strip routed to the path goes back to the Master in the same step:
    // the model refuses the removal while one is routed to it.
    for (const auto& t : e.tracks) {
        if (t->output == id) c.ops.push_back(SetOutput{t->id, kMasterOutput});
    }
    for (const Bus& other : e.buses) {
        if (other.output == id) c.ops.push_back(SetOutput{other.id, kMasterOutput});
    }
    const auto feeding = [&](const std::vector<Send>& sends) {
        for (const Send& sd : sends) {
            if (sd.bus == id) c.ops.push_back(RemoveSend{sd.id});
        }
    };
    for (const auto& t : e.tracks) feeding(t->sends);
    for (const Bus& other : e.buses) feeding(other.sends);
    c.ops.push_back(RemoveBus{id});
    const bool ok = doc_.submit(c, why);
    session_.reportEdit(ok, why);
    refresh();
    return ok;
}

int IoSetupModel::masterPair() const { return doc_.snapshot().mix.bus.outputs[0] / 2 * 2; }

bool IoSetupModel::moveMaster(int pair, std::string& why) {
    refresh();
    if (pairProblem(pair, 2, why)) return false;
    if (pair % 2 != 0) {
        why = "the Master plays on a pair that starts on an odd-numbered output (1, 3, 5...)";
        return false;
    }
    MonitorBus bus = doc_.snapshot().mix.bus;
    if (bus.outputs[0] == pair && bus.outputs[1] == pair + 1) return true;
    bus.outputs = {{static_cast<std::uint16_t>(pair), static_cast<std::uint16_t>(pair + 1)}};
    const bool ok = doc_.submit(SetMonitorBus{bus}, why);
    refresh();
    return ok;
}

bool IoSetupModel::widenPath(int row, int width, std::string& why) {
    refresh();
    const Bus* b = pathAt(row, why);
    if (b == nullptr || pairProblem(b->hardware, width, why)) return false;
    if (b->hardware_width == width) return true;
    const bool ok = doc_.submit(SetBusPath{b->id, b->name, b->hardware, static_cast<std::uint8_t>(width)}, why);
    session_.reportEdit(ok, why);
    refresh();
    return ok;
}

bool IoSetupModel::setMasterPair(int pair) {
    std::string why;
    const bool ok = moveMaster(pair, why);
    session_.reportEdit(ok, why);
    return done(ok, why);
}

bool IoSetupModel::addPath(const QString& name, int pair) {
    return addPathWidth(name, pair, 2);
}

bool IoSetupModel::addPathWidth(const QString& name, int first, int width) {
    std::string why;
    return done(makePath(name.toStdString(), first, width, why), why);
}

bool IoSetupModel::setPathWidth(int row, int width) {
    std::string why;
    return done(widenPath(row, width, why), why);
}

bool IoSetupModel::setPathPair(int row, int pair) {
    std::string why;
    return done(movePath(row, pair, why), why);
}

bool IoSetupModel::renamePath(int row, const QString& name) {
    std::string why;
    return done(namePath(row, name.toStdString(), why), why);
}

bool IoSetupModel::removePath(int row) {
    std::string why;
    return done(dropPath(row, why), why);
}

}  // namespace sonora::ui
