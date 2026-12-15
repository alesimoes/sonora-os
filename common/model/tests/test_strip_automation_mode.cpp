// SPDX-License-Identifier: GPL-3.0-or-later
//
// The automation mode of an aux return and of the Master (ADR-0027 §10):
// Read by default, a trim mode refused, carried by SetBusMix, AddBus and
// SetMonitorBus through the operation codec and the undo window, written
// by the session file (format 37) and filled with "read" in an older one.
#include <string>

#include "model_test.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/session_file.h"

using namespace model_test;

namespace {

struct Rig {
    History h{new_session(settings())};
    Id bus = 0;
};

int build(Rig& r) {
    Ids ids(r.h.current());
    AddBus add;
    add.bus = ids();
    add.name = "Drums Aux";
    std::string error;
    CHECK(r.h.apply(add, error));
    r.bus = add.bus;
    return 0;
}

int test_defaults() {
    CHECK(BusMix{}.automation == AutomationMode::Read);
    CHECK(MonitorBus{}.automation == AutomationMode::Read);
    BusMix a;
    BusMix b;
    b.automation = AutomationMode::Latch;
    CHECK(!(a == b));
    MonitorBus m;
    MonitorBus n;
    n.automation = AutomationMode::Off;
    CHECK(!(m == n));
    return 0;
}

int test_apply_and_trim_refused() {
    Rig r;
    if (build(r) != 0) return 1;
    std::string error;
    BusMix m = *r.h.current().mix.find_bus(r.bus);
    m.automation = AutomationMode::Touch;
    CHECK(r.h.apply(SetBusMix{m}, error));
    CHECK(r.h.current().mix.find_bus(r.bus)->automation == AutomationMode::Touch);
    for (const AutomationMode trim : {AutomationMode::Trim, AutomationMode::WriteTrim}) {
        m.automation = trim;
        CHECK(!r.h.apply(SetBusMix{m}, error));
        CHECK(mentions(error, "automation"));
        CHECK(mentions(error, "trim"));
        MonitorBus mb = r.h.current().mix.bus;
        mb.automation = trim;
        CHECK(!r.h.apply(SetMonitorBus{mb}, error));
        CHECK(mentions(error, "monitor_bus.automation"));
    }
    MonitorBus mb = r.h.current().mix.bus;
    mb.automation = AutomationMode::Write;
    CHECK(r.h.apply(SetMonitorBus{mb}, error));
    CHECK(r.h.current().mix.bus.automation == AutomationMode::Write);
    // A new bus may arrive in a mode; not in a trim mode.
    Ids ids(r.h.current());
    AddBus add;
    add.bus = ids();
    add.name = "Verb";
    add.mix.automation = AutomationMode::WriteTrim;
    CHECK(!r.h.apply(add, error));
    add.mix.automation = AutomationMode::Off;
    CHECK(r.h.apply(add, error));
    CHECK(r.h.current().mix.find_bus(add.bus)->automation == AutomationMode::Off);
    return 0;
}

int test_codec_and_window() {
    Rig r;
    if (build(r) != 0) return 1;
    std::string error;
    BusMix m = *r.h.current().mix.find_bus(r.bus);
    // Read writes no key: the bytes an older peer sends.
    std::string bytes;
    CHECK(encode_operation(SetBusMix{m}, bytes, error));
    CHECK(bytes.find("\"automation\"") == std::string::npos);
    m.automation = AutomationMode::Latch;
    CHECK(encode_operation(SetBusMix{m}, bytes, error));
    CHECK(mentions(bytes, "\"automation\": \"latch\""));
    Operation back;
    CHECK(decode_operation(bytes, back, error));
    const auto* got = back.get_if<SetBusMix>();
    CHECK(got != nullptr && got->mix.automation == AutomationMode::Latch);
    MonitorBus mb;
    mb.automation = AutomationMode::Off;
    CHECK(encode_operation(SetMonitorBus{mb}, bytes, error));
    CHECK(decode_operation(bytes, back, error));
    const auto* gm = back.get_if<SetMonitorBus>();
    CHECK(gm != nullptr && gm->bus.automation == AutomationMode::Off);
    // A trim mode decodes and is refused where it is applied.
    std::string trim = bytes;
    trim.replace(trim.find("\"off\""), 5, "\"trim\"");
    CHECK(decode_operation(trim, back, error));
    std::string unknown = bytes;
    unknown.replace(unknown.find("\"off\""), 5, "\"loud\"");
    CHECK(!decode_operation(unknown, back, error));

    CHECK(r.h.apply(SetBusMix{m}, error));
    CHECK(r.h.apply(SetMonitorBus{mb}, error));
    WindowParts parts;
    CHECK(encode_window(r.h, parts, error));
    std::optional<History> window;
    CHECK(decode_window(parts, window, error));
    CHECK(window.has_value());
    CHECK(window->current().mix.find_bus(r.bus)->automation == AutomationMode::Latch);
    CHECK(window->current().mix.bus.automation == AutomationMode::Off);
    return 0;
}

int test_session_file() {
    CHECK(kFormatVersion == 37);
    Rig r;
    if (build(r) != 0) return 1;
    std::string error;
    BusMix m = *r.h.current().mix.find_bus(r.bus);
    m.automation = AutomationMode::Write;
    CHECK(r.h.apply(SetBusMix{m}, error));
    MonitorBus mb = r.h.current().mix.bus;
    mb.automation = AutomationMode::Touch;
    CHECK(r.h.apply(SetMonitorBus{mb}, error));
    std::string file;
    CHECK(serialize(r.h.current(), WriteInfo{"test", 1}, file, error));
    CHECK(mentions(file, "\"automation_mode\": \"write\""));
    CHECK(mentions(file, "\"automation_mode\": \"touch\""));
    Loaded l;
    LoadError le;
    CHECK(deserialize(file, l, le));
    CHECK(l.snapshot.mix.find_bus(r.bus)->automation == AutomationMode::Write);
    CHECK(l.snapshot.mix.bus.automation == AutomationMode::Touch);

    // A trim mode in the file is refused, naming the key.
    std::string trim = file;
    trim.replace(trim.find("\"automation_mode\": \"write\""), 26, "\"automation_mode\": \"trim\"");
    CHECK(!deserialize(trim, l, le));
    CHECK(mentions(le.text(), "automation_mode"));
    // A current file without the key is refused.
    std::string missing = file;
    const std::string touch = "\n    \"automation_mode\": \"touch\",";
    missing.erase(missing.find(touch), touch.size());
    CHECK(!deserialize(missing, l, le));

    // Version 36: the keys are filled with "read", which is how it played.
    std::string v36 = file;
    v36.replace(v36.find("\"sonora_session\": 37"), 20, "\"sonora_session\": 36");
    for (const char* mode : {"\"automation_mode\": \"write\"", "\"automation_mode\": \"touch\""}) {
        const std::size_t at = v36.find(mode);
        CHECK(at != std::string::npos);
        // The line, its indent and its comma, so the object stays valid.
        const std::size_t from = v36.rfind('\n', at);
        const std::size_t to = v36.find('\n', at);
        v36.erase(from, to - from);
    }
    Loaded old;
    if (!deserialize(v36, old, le)) std::fprintf(stderr, "  %s\n", le.text().c_str());
    CHECK(deserialize(v36, old, le));
    CHECK(old.file_version == 36);
    CHECK(old.snapshot.mix.find_bus(r.bus)->automation == AutomationMode::Read);
    CHECK(old.snapshot.mix.bus.automation == AutomationMode::Read);
    return 0;
}

}  // namespace

int main() {
    int failed = 0;
    int run = 0;
    const auto t = [&](int (*f)()) {
        ++run;
        failed += f();
    };
    t(test_defaults);
    t(test_apply_and_trim_refused);
    t(test_codec_and_window);
    t(test_session_file);
    if (failed != 0) {
        std::fprintf(stderr, "model_strip_automation_mode: %d of %d failed\n", failed, run);
        return 1;
    }
    std::printf("model_strip_automation_mode: %d passed\n", run);
    return 0;
}
