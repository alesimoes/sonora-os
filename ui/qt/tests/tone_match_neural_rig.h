// SPDX-License-Identifier: GPL-3.0-or-later
//
// The rig of the neural Tone Match controller tests (docs/design/
// tone-match-neural.md, ADR-0323/0324): the controller over a real insert
// chain, a scripted trainer and real session folders.
#pragma once

#include <unistd.h>

#include <QCoreApplication>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <thread>

#include "insert_controller.h"
#include "register_types.h"
#include "sonora/api/fake_engine.h"
#include "sonora/json/json.h"
#include "sonora/sha256.h"
#include "sonora/tonematch/fakes.h"
#include "sonora/ui_tone_match/neural_fakes.h"
#include "timeline_document.h"
#include "tone_match_controller.h"

namespace tmn = sonora::ui_tone_match;
namespace tmc = sonora::tonematch;
namespace fs = std::filesystem;

namespace sonora::ui::tm_neural_test {

inline int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

inline std::string write_wav(const fs::path& dir, const char* name, double seconds, int rate = 48000) {
    const fs::path p = dir / name;
    const uint32_t frames = static_cast<uint32_t>(seconds * rate);
    std::ofstream f(p, std::ios::binary);
    auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
    auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
    f.write("RIFF", 4);
    u32(36 + frames * 2);
    f.write("WAVEfmt ", 8);
    u32(16);
    u16(1);
    u16(1);
    u32(rate);
    u32(rate * 2);
    u16(2);
    u16(16);
    f.write("data", 4);
    u32(frames * 2);
    for (uint32_t i = 0; i < frames; ++i) u16(static_cast<uint16_t>(int16_t(8000.0 * std::sin(i * 0.05))));
    return p.string();
}

inline api::PluginInfo native(const std::string& id, std::vector<std::string> keys) {
    api::PluginInfo p;
    p.format = api::PluginFormat::Lv2;
    p.id = "urn:sonora:native:" + id;
    p.name = "Sonora " + id;
    p.inputs = p.outputs = 1;
    for (const auto& k : keys) {
        api::PluginParam q;
        q.index = static_cast<uint32_t>(p.params.size());
        q.key = k;
        q.name = k;
        p.params.push_back(q);
    }
    return p;
}

inline std::string read_file(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

inline void put(const fs::path& p, const std::string& bytes) { std::ofstream(p, std::ios::binary) << bytes; }

inline std::string card_text(const std::string& name, tmc::LicenceLabel licence) {
    tmc::TonematchBlock b = tmc::fakes::fake_block(tmc::Mode::Isolated);
    b.licence_label = licence;
    json::Value root = json::Value::object();
    root.set("name", json::Value::string(name));
    root.set("date", json::Value::string("2026-11-21"));
    root.set("tonematch", tmc::tonematch_value(b));
    std::string out, error;
    json::write(root, out, error);
    return out;
}

struct Rig {
    static int counter() {
        static int n = 0;
        return n++;
    }
    fs::path root, session, base, presets;
    ModelDocument doc{make_empty_session(2, 48000)};
    InsertController inserts{doc};
    std::shared_ptr<tmn::NeuralOutcome> outcome = std::make_shared<tmn::NeuralOutcome>();
    std::shared_ptr<int> runs = std::make_shared<int>(0);
    std::unique_ptr<ToneMatchController> c;
    std::string model_sha;  // the fitted model the fake trainer "wrote"

    explicit Rig(bool with_plugin = true, bool with_base = true) {
        std::error_code ec;
        root = fs::temp_directory_path(ec) / ("sonora-tmn-qt-" + std::to_string(::getpid()) + "-" + std::to_string(counter()));
        session = root / "session";
        base = root / "base";
        presets = root / "presets";
        fs::create_directories(session / "assets" / "tonematch", ec);
        fs::create_directories(base, ec);
        fs::create_directories(presets, ec);
        if (with_base) {
            put(base / "base-a.nam", "base-a");
            put(base / "base-a.card.json", "{\"name\":\"Base model A\",\"training\":{\"use\":\"distributable\"}}");
        }
        api::PluginCatalog cat;
        cat.plugins = api::testing::fake_catalog();
        if (with_plugin) {
            std::vector<std::string> keys;
            for (const auto& s : tmc::param_specs()) keys.push_back(s.id);
            cat.plugins.push_back(native("tonematch", keys));
        }
        inserts.set_catalog(cat);
        c = std::make_unique<ToneMatchController>(inserts);
        ToneMatchNeuralController* n = c->neural();
        n->setLibraryPaths({session.string(), base.string(), presets.string()});
        n->setSessionFolderSource([this] { return session.string(); });
        n->setGpuAvailable(true);
        // An engine that offers plugin.files and takes every request; a test
        // that looks at the model's file slot sets its own link.
        tmn::ModelSlotApply::Link files;
        files.available = [] { return true; };
        files.send = [](uint64_t, const std::string&, const std::string&) { return uint64_t(1); };
        n->setFileLink(std::move(files));
        auto out = outcome;
        auto count = runs;
        n->setRunnerFactory([out, count](std::string&) -> std::unique_ptr<tmn::NeuralRunner> {
            ++*count;
            auto r = std::make_unique<tmn::FakeNeuralRunner>();
            r->steps = tmn::fake_neural_steps(2);
            r->outcome = *out;
            return r;
        });
        // The fake trainer's model: real bytes under their own sha256, with a card.
        const std::string bytes = "fitted-model-" + std::to_string(counter());
        model_sha = sha256_hex(bytes);
        put(session / "assets" / "tonematch" / (model_sha + ".nam"), bytes);
        put(session / "assets" / "tonematch" / (model_sha + ".card.json"),
            card_text("Lead crunch", tmc::LicenceLabel::Distributable));
        *outcome = tmn::fake_report_outcome();
        outcome->report.model = asset();
        outcome->report.features = {{"spectrum", "dB", 0.4f, 1.0f, true, ""}};
    }
    ~Rig() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }

    tmc::ToneModelAsset asset() const {
        tmc::ToneModelAsset a;
        a.sha256 = model_sha;
        a.relative_path = tmc::model_relative_path(model_sha);
        return a;
    }
    ToneMatchNeuralController* nc() const { return c->neural(); }
    QVariantMap nview() const { return nc()->view(); }
    QString nstate() const { return nview().value("state").toString(); }
    bool nen(const char* key) const { return nview().value("enabled").toMap().value(key).toBool(); }
    bool wait_probe() {
        for (int i = 0; i < 20'000'000 && c->probing(); ++i) {
            c->pollNow();
            std::this_thread::yield();
        }
        return !c->probing();
    }
    bool run_to_end() {
        for (int i = 0; i < 1000 && nc()->running(); ++i) nc()->pollNow();
        return !nc()->running();
    }
    void get_ready() {
        c->open(0);
        c->loadReference(QString::fromStdString(write_wav(root, "ref.wav", 8.0)));
        wait_probe();
        c->useRegion();
        c->chooseDi(QString::fromStdString(write_wav(root, "di.wav", 6.0)));
    }
    size_t inserts_on_track() const { return doc.snapshot().edit->tracks[0]->inserts.size(); }
    fs::path state_file_dir() const { return session / "Plugin State"; }
};

}  // namespace sonora::ui::tm_neural_test
