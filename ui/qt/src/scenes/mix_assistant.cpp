// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Mix Assistant window over the demo session: two native steps, checked,
// and one Claude step beside them, unchecked, from a scripted reply (a
// FakeTransport: nothing is sent anywhere). The native plan and the features
// are made from the demo's own tracks and answered by a scripted engine, so
// the picture shows diff rows with real names.
#include <QQmlComponent>
#include <QQuickItem>
#include <QTimer>
#include <QVariantMap>
#include <cstdio>
#include <memory>
#include <string>

#include "assistant_prefs.h"
#include "assistant_runner.h"
#include "features_source.h"
#include "mix_assistant_model.h"
#include "screenshot_scene.h"
#include "sonora/api/mix_assist.h"
#include "sonora/assistant/fake_transport.h"
#include "sonora/assistant/feature_bundle_json.h"
#include "sonora/assistant/key_store.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/operations.h"

namespace sonora::ui {
namespace {

std::string encoded(const model::Operation& op) {
    std::string bytes;
    std::string error;
    model::encode_operation(op, bytes, error);
    return bytes;
}

struct Host {
    MemoryAssistantPrefs prefs;
    assistant::MemoryKeyStore keys;
    assistant::FakeTransport transport;
    std::unique_ptr<AssistantRunner> runner;
    std::unique_ptr<FeaturesSource> features;
    std::unique_ptr<MixAssistantModel> model;
    model::Snapshot snapshot;
    std::string features_json;
    api::MixPlanReply plan;
    std::uint64_t seq = 0;

    void script() {
        const auto& tracks = snapshot.edit->tracks;
        assistant::FeatureBundle bundle;
        bundle.base_revision = snapshot.revision;
        bundle.sample_rate = 48000.0;
        for (const auto& t : tracks) {
            assistant::TrackFeatures f;
            f.track_id = t->id;
            f.name = t->name;
            f.channels = t->channels;
            f.measured.measured = true;
            bundle.tracks.push_back(f);
        }
        std::string error;
        assistant::encode_bundle_json(bundle, features_json, error);

        plan.base_revision = snapshot.revision;
        model::TrackMix gain = *snapshot.mix.find(tracks[0]->id);
        gain.gain_db = -2.5f;
        plan.steps.push_back({"gain.1", "Trim " + tracks[0]->name, "It peaks 2.5 dB above the rest.",
                              {encoded(model::Operation(model::SetMix{gain}))}});
        model::TrackMix pan = *snapshot.mix.find(tracks[1]->id);
        pan.pan = -0.3f;
        plan.steps.push_back({"space.1", "Pan " + tracks[1]->name + " 30 % left",
                              "Two similar tracks share the centre.",
                              {encoded(model::Operation(model::SetMix{pan}))}});

        keys.save("sk-scene-0000000000", error);
        prefs.set_enabled(true);
        transport.reply(200, "{\"steps\":[{\"op\":\"set_track_gain\",\"track\":" +
                                 std::to_string(tracks[2]->id) +
                                 ",\"gain_db\":1.5,\"title\":\"Lift " + tracks[2]->name +
                                 " 1.5 dB\",\"reason\":\"It sits under the others.\"}]}");
    }

    void answer(const std::string& command, std::uint64_t seq_answered) {
        QTimer::singleShot(0, model.get(), [this, command, seq_answered] {
            CommandOutcome r;
            r.seq = seq_answered;
            r.command = command;
            if (command == api::kCommandProposeMixPlan) {
                r.message = api::encode_mix_plan_reply(plan);
                model->on_reply(r);
            } else {
                r.message = features_json;
                features->on_reply(r);
            }
        });
    }
};

class Forward final : public assistant::HttpTransport {
public:
    explicit Forward(assistant::FakeTransport& to) : to_(to) {}
    assistant::TransportStatus post(const assistant::Request& request, const std::string& key,
                                    assistant::Response& out) override {
        return to_.post(request, key, out);
    }

private:
    assistant::FakeTransport& to_;
};

const ShotRegistrar registrar{[] {
    ShotScene s;
    s.name = QStringLiteral("mix-assistant");
    s.take = false;
    s.apply = [](ShotContext& c) {
        auto* host = new Host;
        host->snapshot = c.session.controller().snapshot();
        if (!host->snapshot.edit || host->snapshot.edit->tracks.size() < 3) {
            std::fprintf(stderr, "sonora-ui: mix assistant scene: the session has too few tracks\n");
            delete host;
            return;
        }
        host->script();
        host->runner = std::make_unique<AssistantRunner>(
            host->prefs, host->keys,
            [host](const std::string&) -> std::unique_ptr<assistant::HttpTransport> {
                return std::make_unique<Forward>(host->transport);
            });
        host->features = std::make_unique<FeaturesSource>([host]() -> std::uint64_t {
            host->answer(api::kCommandMixFeatures, ++host->seq);
            return host->seq;
        });
        host->model = std::make_unique<MixAssistantModel>(
            MixAssistantModel::Hooks{
                [host](const std::string& command, const std::string&) -> std::uint64_t {
                    host->answer(command, ++host->seq);
                    return host->seq;
                },
                []() { return true; }, [host]() { return host->snapshot; }},
            *host->runner, *host->features, &c.view);
        host->model->setIntent(QStringLiteral("vocal forward, less mud"));
        host->model->setOpen(true);
        host->model->suggest();

        QQmlComponent comp(c.view.engine(),
                           QUrl(QStringLiteral("qrc:/sonora/qml/MixAssistantWindow.qml")));
        QVariantMap props;
        props.insert(QStringLiteral("assistant"), QVariant::fromValue(static_cast<QObject*>(host->model.get())));
        props.insert(QStringLiteral("shell"), QVariant::fromValue(static_cast<QObject*>(&c.model)));
        QObject* o = comp.createWithInitialProperties(props);
        auto* window = qobject_cast<QQuickItem*>(o);
        if (window == nullptr) {
            std::fprintf(stderr, "sonora-ui: mix assistant scene: %s\n", qPrintable(comp.errorString()));
            delete o;
            return;
        }
        window->setParent(c.view.rootObject());
        window->setParentItem(c.view.rootObject());
        window->setX((c.view.rootObject()->width() - window->width()) / 2);
        window->setY((c.view.rootObject()->height() - window->height()) / 2);
    };
    return s;
}()};

}  // namespace
}  // namespace sonora::ui
