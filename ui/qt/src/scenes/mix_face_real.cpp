// SPDX-License-Identifier: GPL-3.0-or-later
//
// Every faceplate on a real engine with the real bundles
// (sonora-ui --demo-on-engine --engine-socket S --scene mix-face-real-lume):
// one scene per faceplate, drawn or rack. The scene waits for the session
// to open on the engine, makes a track through the engine when the session
// has none, waits for the engine's own catalog to list the processor's LV2
// bundle (urn:sonora:native:<name>, or its -mono twin, whichever the track
// takes), puts it on the first track's last insert slot, opens its panel,
// moves one parameter the faceplate carries and reads it back. Every step
// is said on stderr ("real faceplate: ..."), so a run that stops says where.
// On the fake engine, whose catalog has no such bundle, it says so.
#include <cctype>
#include <cstdio>
#include <memory>
#include <string>

#include "plugin_faceplate.h"
#include "telemetry_scene.h"

namespace sonora::ui {
namespace {

constexpr int kSlot = 9;       // J: nothing puts a plug-in there by itself
constexpr int kPollMs = 500;
constexpr int kPolls = 80;     // 40 s: a first scan of a few hundred bundles takes a while

struct Run {
    Faceplate face;
    int polls = 0;
    int stage = 0;        // 0 session, 1 track, 2 catalog, 3 insert, 4 moved, 5 done
    int waited = 0;       // polls spent in the stage
    bool asked_track = false;
    std::string key;      // the parameter moved
    QString before;
    api::PluginInfo info;
};

void say(const char* what, const std::string& detail = {}) {
    std::fprintf(stderr, "sonora-ui: real faceplate: %s%s%s\n", what, detail.empty() ? "" : ": ", detail.c_str());
}

QString value_text(const ShotContext& c, const std::string& key) {
    return c.inserts.panelValues().value(QString::fromStdString(key)).toMap().value(QStringLiteral("text")).toString();
}

void step(ShotContext c, std::shared_ptr<Run> r);

void again(ShotContext c, std::shared_ptr<Run> r) {
    if (++r->polls > kPolls) {
        say("gave up at stage", std::to_string(r->stage));
        // What the engine did list, so a bundle that is there under another id shows.
        const auto& plugins = c.inserts.controller().plugins();
        say("catalog at the end", std::to_string(plugins.size()) + " entries");
        int shown = 0;
        for (const api::PluginInfo& p : plugins) {
            if (p.id.find("onora") == std::string::npos && p.name.find("onora") == std::string::npos) continue;
            if (++shown > 40) break;
            say("listed", p.id + " \"" + p.name + "\" vendor=\"" + p.vendor + "\"");
        }
        return;
    }
    ++r->waited;
    QTimer::singleShot(kPollMs, &c.view, [c, r]() { step(c, r); });
}

void next(ShotContext c, std::shared_ptr<Run> r, int stage) {
    r->stage = stage;
    r->waited = 0;
    again(c, r);
}

void step(ShotContext c, std::shared_ptr<Run> r) {
    const std::string uri = "urn:sonora:native:" + r->face.native;
    switch (r->stage) {
        case 0: {   // the session is open on the engine
            if (c.session.controller().document().opening() && r->waited < 12) return again(c, r);
            for (const QString& n : c.model.notices()) say("notice", n.toStdString());
            say("session", std::to_string(c.session.trackCount()) + " track(s)");
            return next(c, r, 1);
        }
        case 1: {   // a track to put the plug-in on, made by the engine if there is none
            if (c.session.trackCount() > 0) return next(c, r, 2);
            if (!r->asked_track) {
                r->asked_track = true;
                const bool ok = c.model.invokeWith(QStringLiteral("track.new"), -1, QStringLiteral("1"));
                say(ok ? "asked the engine for a track" : "track.new refused", c.model.statusText().toStdString());
            }
            return again(c, r);
        }
        case 2: {   // the bundle in the engine's catalog, on the slot
            const auto& plugins = c.inserts.controller().plugins();
            if (r->waited <= 1) say("catalog", std::to_string(plugins.size()) + " entries");
            // The mono bundle for a mono track, the stereo one for a stereo track.
            for (const std::string& id : {uri + "-mono", uri}) {
                for (std::size_t i = 0; i < plugins.size(); ++i) {
                    if (plugins[i].id != id) continue;
                    std::string why;
                    if (!c.inserts.controller().add(0, kSlot, static_cast<int>(i), why)) {
                        say("cannot add", id + ": " + why);
                        continue;
                    }
                    r->info = plugins[i];
                    say("added", id);
                    return next(c, r, 3);
                }
            }
            return again(c, r);
        }
        case 3: {   // the insert arrived: its panel, and what the interface made of the entry
            const SlotView v = c.inserts.controller().slot(0, kSlot);
            if (!v.present) return again(c, r);
            if (v.faulted) say("the insert is faulted", v.fault);
            c.inserts.openPanel(0, kSlot);
            const Faceplate* chosen = faceplate_for(r->info);
            std::string keys;
            for (const api::PluginParam& p : r->info.params) keys += (keys.empty() ? "" : " ") + p.key;
            say("entry", "id=" + r->info.id + " name=\"" + r->info.name + "\" vendor=\"" + r->info.vendor +
                             "\" params=[" + keys + "] meters=" + std::to_string(r->info.meters.size()));
            say("chosen", (chosen != nullptr ? chosen->product : std::string("(none: generic panel)")) +
                              " panel=" + c.inserts.panelFaceplate().toStdString());
            for (const std::string& need : r->face.required) {
                bool has = false;
                for (const api::PluginParam& p : r->info.params) has = has || p.key == need;
                if (!has) say("the entry lacks a parameter the faceplate needs", need);
            }
            // One parameter the faceplate carries, to another place.
            r->key = r->face.required.front();
            r->before = value_text(c, r->key);
            const double at = c.inserts.panelValues().value(QString::fromStdString(r->key)).toMap()
                                  .value(QStringLiteral("position")).toDouble();
            c.inserts.paramBegin();
            c.inserts.paramPosition(QString::fromStdString(r->key), at > 0.5 ? 0.2 : 0.8);
            c.inserts.paramEnd();
            return next(c, r, 4);
        }
        case 4: {   // the value the engine holds now, and whether the plug-in publishes meters
            if (r->waited < 3) return again(c, r);
            const QString after = value_text(c, r->key);
            say(after != r->before ? "parameter moved" : "PARAMETER DID NOT MOVE",
                r->key + ": " + r->before.toStdString() + " -> " + after.toStdString());
            int valid = 0;
            const QVariantMap meters = c.inserts.panelMeterValues();
            for (auto it = meters.begin(); it != meters.end(); ++it) valid += it.value().toMap().value(QStringLiteral("valid")).toBool() ? 1 : 0;
            say("meters with data", std::to_string(valid) + " of " + std::to_string(meters.size()));
            say("done", r->face.product);
            r->stage = 5;
            return;
        }
        default: return;
    }
}

ShotScene real(const Faceplate& face) {
    ShotScene s;
    std::string product = face.product.substr(3);   // "SN-LUME" -> "lume"
    for (char& ch : product) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    s.name = QStringLiteral("mix-face-real-") + QString::fromStdString(product);
    s.window = QStringLiteral("mix");
    // No take: the engine starts no plug-in scan while it records, so a
    // rolling demo would keep its catalog empty for as long as the scene waits.
    s.take = false;
    const Faceplate copy = face;
    s.apply = [copy](ShotContext& c) {
        auto run = std::make_shared<Run>();
        run->face = copy;
        step(c, run);
    };
    return s;
}

// One scene per faceplate there is; kept for the life of the process.
const int registered = [] {
    for (const Faceplate& f : faceplates()) new ShotRegistrar(real(f));
    return 0;
}();

}  // namespace
}  // namespace sonora::ui
