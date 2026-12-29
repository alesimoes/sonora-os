// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine_link.h"

#include <QQuickView>
#include <cstdio>

#include "demo_session.h"
#include "engine_wait.h"
#include "register_types.h"
#include "sonora/api/render.h"
#include "sonora/platform/ipc.h"

namespace sonora::ui {

int open_engine_link(const Options& opt, EngineLink& link, const std::function<int(const QString&)>& refuse,
                     const std::function<void()>& on_waiting) {
    const std::string endpoint = opt.engine_socket.isEmpty()
                                     ? platform::default_control_endpoint()
                                     : opt.engine_socket.toStdString();
    const EngineChoice choice = choose_engine(
        {opt.fake_engine, opt.demo, opt.kiosk, opt.demo_on_engine,
         !endpoint.empty() && platform::endpoint_live(endpoint)});
    if (choice != EngineChoice::Fake) {
        std::unique_ptr<client::SocketEngine> s;
        EngineWaiter waiter(QString::fromStdString(endpoint),
                            [&endpoint]() { return platform::endpoint_live(endpoint); },
                            socket_attacher(endpoint,
                                            opt.kiosk ? client::kKioskConnectTimeoutMs : 200, s));
        QQuickView wait_view;
        // 30 s on a desktop behind the splash; the kiosk has its page at once.
        const int grace_steps = opt.kiosk ? 0 : 60;
        const EngineWaiter::Step got = waiter.run(500, [&]() {
            if (on_waiting) on_waiting();
            std::fprintf(stderr, "sonora-ui: waiting for the engine at %s\n", endpoint.c_str());
            register_types();   // the page's Theme
            QString why;
            if (!load_engine_wait_page(wait_view, waiter, why)) {
                std::fprintf(stderr, "sonora-ui: %s\n", qPrintable(why));
            }
            if (!opt.kiosk) wait_view.resize(1280, 720);
            wait_view.show();
            QObject::connect(&wait_view, &QWindow::visibleChanged, &waiter, [&waiter](bool visible) {
                if (!visible) waiter.stop();
            });
        }, grace_steps);
        if (got == EngineWaiter::Step::Waiting) {
            std::fprintf(stderr, "sonora-ui: closed while waiting for the engine: %s\n",
                         qPrintable(waiter.detail()));
            return 1;
        }
        if (got == EngineWaiter::Step::Refused) {
            std::fprintf(stderr, "sonora-ui: %s\n", qPrintable(waiter.refusal()));
            return refuse(waiter.refusal());
        }
        link.socket = s.get();
        link.backend = std::move(s);
        std::fprintf(stderr, "sonora-ui: on the engine at %s\n", endpoint.c_str());
    } else {
        api::testing::FakeEngine::Config fake_config;
        fake_config.tracks = static_cast<uint32_t>(opt.tracks);
        // A loopback cable, out_2 into the last input, so the Latency window
        // measures something here as on a patched interface.
        fake_config.latency_cable = {2, fake_config.tracks, 287};
        // Process Selection With (ADR-0087) on the demo; the fake reads insert=.
        fake_config.capabilities.push_back(api::kCapabilityRenderInsert);
        if (opt.scene != nullptr && opt.scene->cabinet) {
            fake_config.plugins = api::testing::fake_catalog();
            fake_config.plugins.push_back(demo_cabinet_info());
        }
        auto f = std::make_unique<api::testing::FakeEngine>(fake_config);
        link.fake = f.get();
        link.backend = std::move(f);
        if (!opt.fake_engine) {
            link.notice = opt.demo ? "--demo runs on the built-in fake engine, never on the "
                                         "engine at " + endpoint + "; synthetic inputs."
                                       : "No engine is running" +
                                             (endpoint.empty() ? std::string() : " at " + endpoint) +
                                             ": this is the built-in fake engine, with synthetic "
                                             "inputs.";
            std::fprintf(stderr, "sonora-ui: %s\n", link.notice.c_str());
        }
    }
    return -1;
}

}  // namespace sonora::ui
