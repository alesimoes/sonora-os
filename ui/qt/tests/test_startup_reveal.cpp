// SPDX-License-Identifier: GPL-3.0-or-later
//
// The main window is revealed once: when loading ends, when the operator
// skips it, or when something needs an answer. Until then the splash is told.
#include <cstdio>

#include <QCoreApplication>

#include "startup_reveal.h"

using namespace sonora::ui;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

struct Rig {
    bool synced = false;
    bool ask = false;
    int reveals = 0;
    int reports = 0;
    LoadingModel loading{QStringLiteral("Sonora"), QStringLiteral("9"), [this](const EngineFrame&) {
                             LoadFacts f;
                             f.synced = synced;
                             return f;
                         }};
    StartupReveal reveal{loading,
                         {[this](const QString&, double) { ++reports; }, [this]() { return ask; },
                          [this]() { ++reveals; }}};

    Rig() { loading.startup(); }
    void frames(int n) {
        for (int i = 0; i < n; ++i) loading.onFrame(EngineFrame{}, true);
    }
};

}  // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    {
        Rig r;
        r.frames(10);
        CHECK(r.reveals == 0 && r.reports > 0);
        r.synced = true;
        r.frames(10);
        CHECK(r.reveals == 1);
    }
    {
        Rig r;
        r.reveal.skip();
        r.reveal.skip();
        CHECK(r.reveals == 1);
    }
    {
        Rig r;
        r.ask = true;
        r.frames(1);
        CHECK(r.reveals == 1);
    }
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
