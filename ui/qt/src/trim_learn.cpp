// SPDX-License-Identifier: GPL-3.0-or-later
#include "trim_learn.h"

#include <QString>

#include <algorithm>
#include <cmath>

namespace sonora::ui {

namespace {

const api::PluginParam* param_of(const api::PluginInfo& p, const char* key) {
    for (const api::PluginParam& each : p.params)
        if (each.key == key) return &each;
    return nullptr;
}

float read(const api::PluginInfo& p, const TrimValueOf& value_of, const char* key) {
    const api::PluginParam* c = param_of(p, key);
    return c != nullptr && value_of ? value_of(*c) : 0.0f;
}

}  // namespace

QVariantMap trim_learn_view(const api::PluginInfo& p, const TrimValueOf& value_of, const double* rms) {
    QVariantMap v;
    const bool match = param_of(p, "match_take") != nullptr;
    const bool usable = match || param_of(p, "hold") != nullptr;
    v.insert(QStringLiteral("visible"), usable);
    if (!usable) return v;
    const bool held = match ? read(p, value_of, "mode") > 0.5f && read(p, value_of, "match_lock") > 0.5f
                            : read(p, value_of, "hold") > 0.5f;
    const bool busy = held && rms != nullptr && *rms < 0.0;
    QString text;
    if (!held)
        text = match ? QStringLiteral("Following the track: the tone can move. Press Learn and play the passage.")
                     : QStringLiteral("Following the programme: the tone can move. Press Analyze and play the passage.");
    else if (busy)
        text = QStringLiteral("%1: play the passage... %2 %")
                   .arg(match ? QStringLiteral("Learning") : QStringLiteral("Analysing"))
                   .arg(static_cast<int>(std::lround(std::clamp(-*rms - 1.0, 0.0, 1.0) * 100.0)));
    else if (rms == nullptr)
        text = QStringLiteral("Waiting for audio.");
    else
        text = QStringLiteral("Locked: the correction does not move.");
    v.insert(QStringLiteral("label"), match ? QStringLiteral("LEARN") : QStringLiteral("ANALYZE"));
    v.insert(QStringLiteral("held"), held);
    v.insert(QStringLiteral("busy"), busy);
    v.insert(QStringLiteral("text"), text);
    return v;
}

std::vector<std::pair<std::string, float>> trim_learn_writes(const api::PluginInfo& p, const TrimValueOf& value_of,
                                                             bool file_loaded, bool off) {
    std::vector<std::pair<std::string, float>> out;
    const auto set = [&](const char* key, float value) {
        if (param_of(p, key) != nullptr) out.emplace_back(key, value);
    };
    if (param_of(p, "match_take") != nullptr) {
        if (off) {
            set("match_lock", 0.0f);
            return out;
        }
        set("mode", 1.0f);
        if (file_loaded) set("target", 3.0f);  // the File step
        set("match_lock", 1.0f);
        set("match_take", read(p, value_of, "match_take") + 1.0f);
    } else if (param_of(p, "hold") != nullptr) {
        if (off) {
            set("hold", 0.0f);
            return out;
        }
        // Loudness is a Modern stage; the Master's Modern sound is Classic's
        // until it is turned. A track's engine is left as it is.
        if (param_of(p, "loud") != nullptr) set("engine", 1.0f);
        set("hold", read(p, value_of, "hold") + 1.0f);
    }
    return out;
}

}  // namespace sonora::ui
