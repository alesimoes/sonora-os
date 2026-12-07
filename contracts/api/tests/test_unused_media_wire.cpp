// SPDX-License-Identifier: GPL-3.0-or-later
//
// Remove unused audio (ADR-0358, protocol 121): the report, remove, refusal
// and trash texts round-trip and refuse what this version does not write;
// the command crosses the wire codec intact; and FakeEngine scans, moves to
// its trash, restores and purges, refusing a stale token, a path the report
// did not list and anything while a take records.
#include <cstdio>
#include <string>

#include "sonora/api/fake_engine.h"
#include "sonora/api/unused_media.h"
#include "sonora/api/wire.h"
#include "sonora/model/op_codec.h"
#include "sonora/model/operations.h"

using namespace sonora::api;
using sonora::DispatchResult;
using sonora::api::testing::FakeEngine;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

std::vector<UnusedMediaEntry> sample_entries() {
    return {{"Audio Files/Vox_03.wav", 1000, UnusedMediaKind::Take, 1795600000000ull},
            {"Audio Files/Loop=1.wav", 250, UnusedMediaKind::Import, 1795600000001ull},
            {"Rendered/Bus 1.wav", 7, UnusedMediaKind::Render, 0},
            {"Audio Files/.peaks/Old.pk", 3, UnusedMediaKind::Sidecar, 5}};
}

UnusedMediaReport sample_report() {
    UnusedMediaReport r;
    r.token = 77;
    r.entries = sample_entries();
    r.total_bytes = 1260;
    return r;
}

void version() { CHECK(kProtocolVersion == 121); }

void round_trips() {
    std::string why;
    const UnusedMediaReport report = sample_report();
    CHECK(validate_unused_media_report(report).empty());
    UnusedMediaReport back;
    CHECK(decode_unused_media_report(encode_unused_media_report(report), back, why) &&
          back == report);

    UnusedMediaReport refused;
    refused.refusal = UnusedMediaRefusal::UnparsableSession;
    refused.refused_file = "Session File Backups/A.bak.003.sonora";
    CHECK(decode_unused_media_report(encode_unused_media_report(refused), back, why) &&
          back == refused);

    const UnusedMediaRemove remove{77, {"Audio Files/Vox_03.wav", "Rendered/Bus 1.wav"}};
    UnusedMediaRemove rback;
    CHECK(decode_unused_media_remove(encode_unused_media_remove(remove), rback, why) &&
          rback == remove);

    const UnusedMediaRefusalInfo stale{UnusedMediaRefusal::StaleToken, ""};
    UnusedMediaRefusalInfo iback;
    CHECK(decode_unused_media_refusal(encode_unused_media_refusal(stale), iback, why) &&
          iback == stale);

    const TrashList list{{{"2026-12-07-1630", 3, 1257}, {"2026-12-07-1630-2", 1, 3}}};
    TrashList lback;
    CHECK(decode_trash_list(encode_trash_list(list), lback, why) && lback == list);
    CHECK(decode_trash_list(encode_trash_list(TrashList{}), lback, why) && lback.batches.empty());

    // A later format adds keys this decoder skips.
    std::string later = encode_unused_media_report(report);
    later.replace(0, std::string("unused.report=1").size(), "unused.report=2");
    CHECK(decode_unused_media_report(later + "scanned_ms=4\n", back, why) && back == report);
}

void refusals() {
    UnusedMediaReport r = sample_report();
    std::string why;
    r.entries[0].path = "/abs/Vox.wav";
    CHECK(!validate_unused_media_report(r).empty());
    r.entries[0].path = "Audio Files/../../etc/passwd";
    CHECK(!validate_unused_media_report(r).empty());
    r = sample_report();
    r.total_bytes = 1;
    CHECK(!validate_unused_media_report(r).empty());
    r = sample_report();
    r.entries[1].path = r.entries[0].path;
    CHECK(!validate_unused_media_report(r).empty());
    r = sample_report();
    r.token = 0;
    CHECK(!validate_unused_media_report(r).empty());
    UnusedMediaReport refused;
    refused.refusal = UnusedMediaRefusal::UnparsableSession;
    CHECK(!validate_unused_media_report(refused).empty());   // names no file

    UnusedMediaReport out;
    CHECK(!decode_unused_media_report("unused.report=1\ntoken=1\n", out, why));
    CHECK(!decode_unused_media_report("unused.report=1\ntoken=1\ntoken=1\ntotal=0\nrefusal=none\n",
                                      out, why));
    CHECK(!decode_unused_media_report(
        "unused.report=1\ntoken=1\ntotal=0\nrefusal=none\nentry=take\t0\t0\n", out, why));
    CHECK(!decode_unused_media_report(
        "unused.report=1\ntoken=1\ntotal=0\nrefusal=gone\n", out, why));
    CHECK(!decode_unused_media_report("unused.remove=1\ntoken=1\n", out, why));
    CHECK(!decode_unused_media_report("unused.report=1\ntoken=1\x01\ntotal=0\nrefusal=none\n",
                                      out, why));

    UnusedMediaRemove rm;
    CHECK(!decode_unused_media_remove("unused.remove=1\ntoken=5\n", rm, why));   // no path
    CHECK(!decode_unused_media_remove("unused.remove=1\npath=a.wav\n", rm, why));  // no token
    CHECK(!decode_unused_media_remove("unused.remove=1\ntoken=5\npath=a.wav\npath=a.wav\n", rm,
                                      why));
    UnusedMediaRefusalInfo info;
    CHECK(!decode_unused_media_refusal("unused.refusal=1\nreason=none\n", info, why));
    TrashList list;
    CHECK(!decode_trash_list("trash.list=1\nbatch=Bad Name\t1\t1\n", list, why));
    CHECK(!decode_trash_list("trash.list=1\nbatch=a\t1\t1\nbatch=a\t1\t1\n", list, why));
}

void crosses_the_wire() {
    CommandRequest r;
    r.seq = 3;
    r.command = kCommandRemoveUnusedMedia;
    r.target = -1;
    r.argument = encode_unused_media_remove({9, {"Audio Files/Vox_03.wav"}});
    std::string bytes, error;
    wire::encode(r, bytes);
    CommandRequest back;
    CHECK(wire::decode(bytes, back, error));
    UnusedMediaRemove rm;
    CHECK(back.command == kCommandRemoveUnusedMedia &&
          decode_unused_media_remove(back.argument, rm, error) && rm.token == 9);
}

struct Rig {
    FakeEngine engine;
    Inbox in;

    explicit Rig(const FakeEngine::Config& cfg) : engine(cfg) {
        std::string error;
        CHECK(engine.connect(error));
    }

    CommandReply reply_to(uint64_t seq) {
        in.clear();
        engine.poll(in);
        for (const CommandReply& c : in.replies)
            if (c.seq == seq) return c;
        return CommandReply{seq, DispatchResult::UnknownCommand, "no reply"};
    }

    CommandReply command(const char* id, std::string argument = {}, int32_t target = -1) {
        CommandRequest r;
        r.command = id;
        r.target = target;
        r.argument = std::move(argument);
        return reply_to(engine.send(r));
    }

    UnusedMediaReport scan() {
        const CommandReply r = command(kCommandScanUnusedMedia);
        UnusedMediaReport report;
        std::string why;
        CHECK(r.result == DispatchResult::Ok && decode_unused_media_report(r.message, report, why));
        return report;
    }

    UnusedMediaRefusal refusal_of(const CommandReply& r) {
        UnusedMediaRefusalInfo info;
        std::string why;
        if (r.result == DispatchResult::Ok || !decode_unused_media_refusal(r.message, info, why)) {
            return UnusedMediaRefusal::None;
        }
        return info.reason;
    }

    TrashList trash(const CommandReply& r) {
        TrashList list;
        std::string why;
        CHECK(r.result == DispatchResult::Ok && decode_trash_list(r.message, list, why));
        return list;
    }
};

FakeEngine::Config opted_in() {
    FakeEngine::Config cfg;
    cfg.tracks = 2;
    cfg.capabilities.push_back(kCapabilityUnusedMedia);
    cfg.unused_media = sample_entries();
    return cfg;
}

void without_the_capability_it_is_unknown() {
    FakeEngine::Config cfg;
    cfg.tracks = 2;
    Rig rig(cfg);
    CHECK(rig.command(kCommandScanUnusedMedia).result == DispatchResult::UnknownCommand);
}

void scan_remove_restore_purge() {
    Rig rig(opted_in());
    UnusedMediaReport report = rig.scan();
    CHECK(report.token != 0 && report.entries == sample_entries() && report.total_bytes == 1260);

    // A path the report did not list: refused, nothing moved.
    CommandReply r = rig.command(kCommandRemoveUnusedMedia,
                                 encode_unused_media_remove({report.token, {"Audio Files/Keep.wav"}}));
    CHECK(rig.refusal_of(r) == UnusedMediaRefusal::NotInReport);

    r = rig.command(kCommandRemoveUnusedMedia,
                    encode_unused_media_remove({report.token, {"Audio Files/Vox_03.wav"}}));
    TrashList list = rig.trash(r);
    CHECK(list.batches.size() == 1 && list.batches[0].files == 1 && list.batches[0].bytes == 1000);
    CHECK(rig.scan().entries.size() == 3);
    CHECK(rig.trash(rig.command(kCommandListSessionTrash)) == list);

    // The spent token is stale.
    r = rig.command(kCommandRemoveUnusedMedia,
                    encode_unused_media_remove({report.token, {"Rendered/Bus 1.wav"}}));
    CHECK(rig.refusal_of(r) == UnusedMediaRefusal::StaleToken);

    r = rig.command(kCommandRestoreTrash, "nope");
    CHECK(rig.refusal_of(r) == UnusedMediaRefusal::NoSuchBatch);
    CHECK(rig.trash(rig.command(kCommandRestoreTrash, list.batches[0].name)).batches.empty());
    CHECK(rig.scan().entries.size() == 4);

    report = rig.scan();
    rig.command(kCommandRemoveUnusedMedia,
                encode_unused_media_remove({report.token, {"Rendered/Bus 1.wav"}}));
    CHECK(rig.trash(rig.command(kCommandPurgeTrash, "")).batches.empty());
    CHECK(rig.scan().entries.size() == 3);   // purged for good
}

void a_model_change_makes_the_token_stale() {
    Rig rig(opted_in());
    const UnusedMediaReport report = rig.scan();
    sonora::model::AddSource add;
    add.source.id = rig.engine.document().next_id;
    add.source.path = "Audio Files/Vox_03.wav";
    add.source.length = 48000;
    add.source.kind = sonora::model::SourceKind::Imported;
    ModelRequest m;
    m.action = ModelAction::Apply;
    std::string error;
    CHECK(sonora::model::encode_operation(add, m.op, error));
    CHECK(rig.reply_to(rig.engine.submit(m)).result == DispatchResult::Ok);
    const CommandReply r = rig.command(
        kCommandRemoveUnusedMedia, encode_unused_media_remove({report.token, {"Audio Files/Vox_03.wav"}}));
    CHECK(rig.refusal_of(r) == UnusedMediaRefusal::StaleToken);
    CHECK(rig.scan().entries.size() == 4);
}

void refused_while_recording() {
    Rig rig(opted_in());
    const UnusedMediaReport report = rig.scan();
    CHECK(rig.command("track.toggle_arm", {}, 0).result == DispatchResult::Ok);
    CHECK(rig.command("transport.record", {}, 0).result == DispatchResult::Ok);
    const UnusedMediaReport during = rig.scan();
    CHECK(during.refusal == UnusedMediaRefusal::Recording && during.entries.empty());
    const CommandReply r = rig.command(
        kCommandRemoveUnusedMedia, encode_unused_media_remove({report.token, {"Audio Files/Vox_03.wav"}}));
    CHECK(rig.refusal_of(r) == UnusedMediaRefusal::Recording);
    CHECK(rig.command("transport.stop", {}, 0).result == DispatchResult::Ok);
}

void an_unparsable_session_refuses_the_scan() {
    FakeEngine::Config cfg = opted_in();
    cfg.unused_scan_refusal = {UnusedMediaRefusal::UnparsableSession, "Old Mix.sonora"};
    Rig rig(cfg);
    const UnusedMediaReport report = rig.scan();
    CHECK(report.refusal == UnusedMediaRefusal::UnparsableSession && report.entries.empty() &&
          report.refused_file == "Old Mix.sonora");
    CHECK(unused_media_refusal_words({report.refusal, report.refused_file}).find("Old Mix.sonora") !=
          std::string::npos);
}

}  // namespace

int main() {
    version();
    round_trips();
    refusals();
    crosses_the_wire();
    without_the_capability_it_is_unknown();
    scan_remove_restore_purge();
    a_model_change_makes_the_token_stale();
    refused_while_recording();
    an_unparsable_session_refuses_the_scan();
    if (failures != 0) {
        std::fprintf(stderr, "api_unused_media: %d failed\n", failures);
        return 1;
    }
    std::printf("api_unused_media: passed\n");
    return 0;
}
