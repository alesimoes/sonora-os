// SPDX-License-Identifier: GPL-3.0-or-later
//
// The loudness monitor tap's control half (ADR-0354 §1, §4): the commands
// select engine strips the document has and refuse the rest; the selection
// follows its track through a reorder, and switches off when the strip is
// removed or another session opens; reset leaves the source alone.
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "sonora/api/loudness_monitor.h"
#include "sonora/command.h"
#include "sonora/monitor_tap.h"
#include "sonora/monitor_tap_commands.h"
#include "sonora/monitor_tap_follower.h"

namespace {

using sonora::MonitorTap;
using sonora::MonitorTapFollower;
using sonora::TapSource;
namespace api = sonora::api;
namespace model = sonora::model;

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

model::Snapshot doc(const std::vector<model::Id>& tracks, const std::vector<model::Id>& buses,
                    const std::string& session = "s1") {
    auto edit = std::make_shared<model::EditState>();
    for (model::Id id : tracks) {
        auto t = std::make_shared<model::TrackEdit>();
        t->id = id;
        edit->tracks.push_back(t);
    }
    for (model::Id id : buses) {
        model::Bus b;
        b.id = id;
        edit->buses.push_back(b);
    }
    model::Snapshot s;
    s.edit = edit;
    s.settings.session_id = session;
    return s;
}

std::string arg(api::MonitorSourceKind kind, uint32_t id = 0) {
    api::SetLoudnessMonitorSource s;
    s.kind = kind;
    s.strip_id = id;
    return api::encode_monitor_source(s);
}

void commands_select_and_refuse() {
    MonitorTap tap;
    CHECK(tap.prepare(48000, 256));
    MonitorTapFollower follower(tap, 4, 2);
    model::Snapshot now = doc({11, 12, 13}, {21});
    sonora::CommandRegistry reg;
    sonora::install_monitor_tap_commands(reg, follower, [&now]() { return now; });
    CHECK(reg.implemented(api::kCommandLoudnessMonitorSource));
    CHECK(reg.implemented(api::kCommandLoudnessMonitorReset));

    sonora::CommandContext c;
    std::string why;
    c.argument = arg(api::MonitorSourceKind::Track, 2);
    CHECK(reg.dispatch(api::kCommandLoudnessMonitorSource, c, why) == sonora::DispatchResult::Ok);
    CHECK(tap.selected_kind() == TapSource::Track && tap.selected_index() == 2);

    // The engine has room for four tracks, the document has three.
    c.argument = arg(api::MonitorSourceKind::Track, 3);
    CHECK(reg.dispatch(api::kCommandLoudnessMonitorSource, c, why) ==
          sonora::DispatchResult::Failed);
    CHECK(why.find("no track 4") != std::string::npos);
    c.argument = arg(api::MonitorSourceKind::Bus, 1);
    CHECK(reg.dispatch(api::kCommandLoudnessMonitorSource, c, why) ==
          sonora::DispatchResult::Failed);
    c.argument = "loud";
    CHECK(reg.dispatch(api::kCommandLoudnessMonitorSource, c, why) ==
          sonora::DispatchResult::Failed);
    CHECK(tap.selected_kind() == TapSource::Track && tap.selected_index() == 2);

    c.argument = "";
    CHECK(reg.dispatch(api::kCommandLoudnessMonitorReset, c, why) == sonora::DispatchResult::Ok);
    CHECK(tap.selected_kind() == TapSource::Track);
    c.argument = "x";
    CHECK(reg.dispatch(api::kCommandLoudnessMonitorReset, c, why) ==
          sonora::DispatchResult::Failed);

    c.argument = arg(api::MonitorSourceKind::Bus, 0);
    CHECK(reg.dispatch(api::kCommandLoudnessMonitorSource, c, why) == sonora::DispatchResult::Ok);
    CHECK(tap.selected_kind() == TapSource::Bus && tap.selected_index() == 0);
}

void follows_reorder_and_removal() {
    MonitorTap tap;
    CHECK(tap.prepare(48000, 256));
    MonitorTapFollower follower(tap, 8, 2);
    std::string why;
    api::SetLoudnessMonitorSource s;
    s.kind = api::MonitorSourceKind::Track;
    s.strip_id = 1;
    CHECK(follower.select(s, doc({11, 12, 13}, {}), why));

    follower.follow(doc({12, 11, 13}, {}));   // moved up
    CHECK(tap.selected_kind() == TapSource::Track && tap.selected_index() == 0);
    follower.follow(doc({11, 13}, {}));       // removed
    CHECK(tap.selected_kind() == TapSource::Off);

    s.kind = api::MonitorSourceKind::Master;
    s.strip_id = 0;
    CHECK(follower.select(s, doc({11}, {}), why));
    follower.follow(doc({11, 14}, {}));
    CHECK(tap.selected_kind() == TapSource::Master);
    follower.follow(doc({11}, {}, "s2"));     // another session opened
    CHECK(tap.selected_kind() == TapSource::Off);

    s.kind = api::MonitorSourceKind::Bus;
    s.strip_id = 1;
    CHECK(follower.select(s, doc({}, {21, 22}), why));
    follower.follow(doc({}, {22}));
    CHECK(tap.selected_kind() == TapSource::Bus && tap.selected_index() == 0);
    follower.follow(doc({}, {21}));
    CHECK(tap.selected_kind() == TapSource::Off);
}

}  // namespace

int main() {
    commands_select_and_refuse();
    follows_reorder_and_removal();
    if (failures != 0) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("monitor tap follower: ok");
    return 0;
}
