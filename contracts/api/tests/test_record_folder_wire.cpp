// SPDX-License-Identifier: GPL-3.0-or-later
// Protocol 76 (ADR-0204 amendment of 2026-11-15): the default record folder
// crosses the wire with the other engine settings, validate() refuses one
// that is not an absolute folder in words, the RecordFolder refusal decodes,
// and the fake refuses a folder as the engine's own check would.
#include <cstdio>
#include <string>

#include "sonora/api/engine_settings.h"
#include "sonora/api/fake_engine_settings.h"
#include "sonora/api/messages.h"
#include "sonora/api/wire.h"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                            \
        }                                                                        \
    } while (0)

using namespace sonora::api;

namespace {

bool mentions(const std::string& s, const char* what) { return s.find(what) != std::string::npos; }

int round_trip() {
    CHECK(kProtocolVersion >= 76);
    std::string bytes;
    std::string error;

    EngineSettingsSet set;
    set.seq = 9;
    set.settings.device_id = "hw:UMC1820";
    set.settings.record_folder = "/media/takes/Sonora Sessions";
    wire::encode(set, bytes);
    EngineSettingsSet set_back;
    CHECK(wire::decode(bytes, set_back, error));
    CHECK(set_back.settings == set.settings);
    CHECK(set_back.settings.record_folder == "/media/takes/Sonora Sessions");

    // Empty is a value: the sessions folder.
    set.settings.record_folder.clear();
    wire::encode(set, bytes);
    CHECK(wire::decode(bytes, set_back, error) && set_back.settings.record_folder.empty());

    // A relative folder still decodes: the engine refuses it in words.
    set.settings.record_folder = "takes";
    wire::encode(set, bytes);
    CHECK(wire::decode(bytes, set_back, error) && set_back.settings.record_folder == "takes");

    // The settings differ by the folder alone.
    EngineSettings a;
    EngineSettings b;
    b.record_folder = "/x";
    CHECK(a != b);

    EngineSettingsReport report;
    report.seq = 10;
    report.settings.record_folder = "/srv/rec";
    report.refusal = SettingsRefusal::RecordFolder;
    report.reason = "record folder /srv/rec cannot be written";
    wire::encode(report, bytes);
    EngineSettingsReport back;
    CHECK(wire::decode(bytes, back, error));
    CHECK(back.refusal == SettingsRefusal::RecordFolder && back.reason == report.reason);
    CHECK(back.settings.record_folder == "/srv/rec");
    // AutosaveKeep (8) came after it in 105 (ADR-0303).
    CHECK(static_cast<uint32_t>(SettingsRefusal::RecordFolder) == 7 && kLastSettingsRefusal == 8);
    return 0;
}

int over_the_cap() {
    std::string bytes;
    std::string error;
    EngineSettingsSet set;
    set.settings.record_folder = "/" + std::string(kMaxRecordFolderBytes, 'a');
    wire::encode(set, bytes);
    EngineSettingsSet back;
    CHECK(!wire::decode(bytes, back, error));
    CHECK(mentions(error, "a record folder") && mentions(error, "over the cap"));

    // A set from before 76 (no folder) is cut short here, not misread.
    set.settings.record_folder.clear();
    wire::encode(set, bytes);
    CHECK(!wire::decode(bytes.substr(0, bytes.size() - 4), back, error));
    CHECK(mentions(error, "cut short"));
    return 0;
}

int validation() {
    std::string why;
    EngineSettings s;
    s.record_folder = "/home/op/Takes";
    CHECK(validate(s, why) == SettingsRefusal::None && why.empty());
    s.record_folder = "C:\\Takes";
    CHECK(validate(s, why) == SettingsRefusal::None);
    s.record_folder = "D:/Takes";
    CHECK(validate(s, why) == SettingsRefusal::None);
    s.record_folder = "\\\\nas\\takes";
    CHECK(validate(s, why) == SettingsRefusal::None);

    s.record_folder = "Takes";
    CHECK(validate(s, why) == SettingsRefusal::RecordFolder);
    CHECK(mentions(why, "\"Takes\"") && mentions(why, "not an absolute folder"));
    s.record_folder = "~/Takes";
    CHECK(validate(s, why) == SettingsRefusal::RecordFolder);
    s.record_folder = "C:";
    CHECK(validate(s, why) == SettingsRefusal::RecordFolder);
    s.record_folder = "/takes\n";
    CHECK(validate(s, why) == SettingsRefusal::RecordFolder && mentions(why, "control byte 10"));
    s.record_folder = "/" + std::string(kMaxRecordFolderBytes, 'a');
    CHECK(validate(s, why) == SettingsRefusal::RecordFolder && mentions(why, "over the cap"));

    // Declaration order: a bad buffer is named before a bad folder.
    s.record_folder = "Takes";
    s.buffer_frames = 1;
    CHECK(validate(s, why) == SettingsRefusal::BufferFrames);
    return 0;
}

int fake_store() {
    FakeEngineSettings fake;
    EngineSettingsSet set;
    set.seq = 3;
    set.settings.record_folder = "/media/usb/Takes";
    EngineSettingsReport r = fake.set(set);
    CHECK(r.refusal == SettingsRefusal::None && fake.held().record_folder == "/media/usb/Takes");
    // The folder applies to the next new session; nothing waits on a restart.
    CHECK(r.pending == 0);

    fake.refuse_record_folder("record folder /media/gone cannot be made: no such device");
    set.settings.record_folder = "/media/gone";
    r = fake.set(set);
    CHECK(r.refusal == SettingsRefusal::RecordFolder && mentions(r.reason, "/media/gone"));
    CHECK(fake.held().record_folder == "/media/usb/Takes" && fake.refusals() == 1);

    // A set that keeps the folder is not refused for it.
    set.settings.record_folder = "/media/usb/Takes";
    set.settings.backup_count = 4;
    r = fake.set(set);
    CHECK(r.refusal == SettingsRefusal::None && fake.held().backup_count == 4);

    // Held but not in use (unusable at start): said, so the window does not
    // claim new sessions go there; the flag crosses the wire.
    fake.refuse_record_folder("");
    fake.record_folder_unusable();
    r = fake.report();
    CHECK(r.pending == kSettingsPendingRecordFolder);
    std::string bytes;
    std::string error;
    wire::encode(r, bytes);
    EngineSettingsReport back;
    CHECK(wire::decode(bytes, back, error) && back.pending == kSettingsPendingRecordFolder);
    // A set that keeps it, once it can be used, takes it.
    r = fake.set(set);
    CHECK(r.refusal == SettingsRefusal::None && r.pending == 0);
    return 0;
}

}  // namespace

int main() {
    if (round_trip() != 0) return 1;
    if (over_the_cap() != 0) return 1;
    if (validation() != 0) return 1;
    if (fake_store() != 0) return 1;
    std::puts("record folder wire: ok");
    return 0;
}
