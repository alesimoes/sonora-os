// SPDX-License-Identifier: GPL-3.0-or-later
//
// Remove unused audio (ADR-0358, protocol 121) on FakeEngine: scan read in
// pages, remove by ranges into a named batch, restore, purge of the named
// batches only; refusals for a stale token, an index past the report,
// recording, busy, a restore conflict, a bad batch name; the partial rule
// of an IoError; overflow and odd names counted, not lost.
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
        const CommandReply reply = reply_to(engine.send(r));
        CHECK(reply.message.size() <= wire::kMaxText);
        return reply;
    }

    // Scan and every page after it, as the dialog reads them.
    UnusedMediaReport scan(std::size_t* pages = nullptr) {
        UnusedMediaReport report;
        UnusedMediaPage page;
        std::string why;
        CommandReply r = command(kCommandScanUnusedMedia);
        std::size_t n = 0;
        while (r.result == DispatchResult::Ok && decode_unused_media_page(r.message, page, why) &&
               append_unused_media_page(report, page, why)) {
            ++n;
            if (report.entries.size() == page.count) break;
            r = command(kCommandUnusedMediaPage,
                        encode_unused_media_page_request({report.token, report.entries.size()}));
        }
        CHECK(report.entries.size() == page.count);
        if (pages != nullptr) *pages = n;
        return report;
    }

    UnusedMediaRefusalInfo refusal_of(const CommandReply& r) {
        UnusedMediaRefusalInfo info;
        std::string why;
        if (r.result == DispatchResult::Ok || !decode_unused_media_refusal(r.message, info, why)) {
            return {};
        }
        return info;
    }

    CommandReply remove(uint64_t token, std::vector<uint64_t> indices) {
        return command(kCommandRemoveUnusedMedia,
                       encode_unused_media_remove({token, unused_media_ranges(indices)}));
    }

    TrashList trash(const CommandReply& r) {
        TrashList list;
        std::string why;
        CHECK(r.result == DispatchResult::Ok && decode_trash_list(r.message, list, why));
        return list;
    }

    TrashList trash() { return trash(command(kCommandListSessionTrash)); }
};

FakeEngine::Config opted_in() {
    FakeEngine::Config cfg;
    cfg.tracks = 2;
    cfg.capabilities.push_back(kCapabilityUnusedMedia);
    cfg.unused_media = sample_entries();
    return cfg;
}

void without_the_capability_it_is_not_implemented() {
    FakeEngine::Config cfg;
    cfg.tracks = 2;
    Rig rig(cfg);
    CHECK(rig.command(kCommandScanUnusedMedia).result == DispatchResult::NotImplemented);
}

void scan_remove_restore_purge() {
    Rig rig(opted_in());
    UnusedMediaReport report = rig.scan();
    CHECK(report.token != 0 && report.entries == sample_entries() && report.total_bytes == 1260);

    CommandReply r = rig.remove(report.token, {4});
    CHECK(rig.refusal_of(r).reason == UnusedMediaRefusal::BadArgument);

    r = rig.remove(report.token, {0, 2});
    UnusedMediaRemoved removed;
    std::string why;
    CHECK(r.result == DispatchResult::Ok && decode_unused_media_removed(r.message, removed, why));
    CHECK(removed.files == 2 && removed.bytes == 1007 && is_trash_batch_name(removed.batch));
    TrashList list = rig.trash();
    CHECK(list.batches.size() == 1 && list.batches[0].name == removed.batch &&
          list.batches[0].files == 2);
    CHECK(rig.scan().entries.size() == 2);

    // The spent token is stale.
    CHECK(rig.refusal_of(rig.remove(report.token, {0})).reason == UnusedMediaRefusal::StaleToken);

    CHECK(rig.refusal_of(rig.command(kCommandRestoreTrash, "nope")).reason ==
          UnusedMediaRefusal::NoSuchBatch);
    CHECK(rig.refusal_of(rig.command(kCommandRestoreTrash, "../x")).reason ==
          UnusedMediaRefusal::BadArgument);
    CHECK(rig.trash(rig.command(kCommandRestoreTrash, removed.batch)).batches.empty());
    CHECK(rig.scan().entries.size() == 4);

    // Purge takes only the batches the operator confirmed: one made after
    // the list it saw stays.
    report = rig.scan();
    CHECK(rig.remove(report.token, {2}).result == DispatchResult::Ok);
    const TrashList seen = rig.trash();
    report = rig.scan();
    CHECK(rig.remove(report.token, {0}).result == DispatchResult::Ok);
    CHECK(rig.refusal_of(rig.command(kCommandPurgeTrash, "")).reason ==
          UnusedMediaRefusal::BadArgument);
    CHECK(rig.refusal_of(rig.command(kCommandPurgeTrash, "*")).reason ==
          UnusedMediaRefusal::BadArgument);
    TrashPurge purge;
    for (const TrashBatch& b : seen.batches) purge.batches.push_back(b.name);
    list = rig.trash(rig.command(kCommandPurgeTrash, encode_trash_purge(purge)));
    CHECK(list.batches.size() == 1 && list.batches[0].name != seen.batches[0].name);
    CHECK(rig.scan().entries.size() == 2);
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
    CHECK(rig.refusal_of(rig.remove(report.token, {0})).reason == UnusedMediaRefusal::StaleToken);
    CHECK(rig.refusal_of(rig.command(kCommandUnusedMediaPage,
                                     encode_unused_media_page_request({report.token, 0})))
              .reason == UnusedMediaRefusal::StaleToken);
    CHECK(rig.scan().entries.size() == 4);
}

void refused_while_recording_or_busy() {
    Rig rig(opted_in());
    const UnusedMediaReport report = rig.scan();
    CHECK(rig.command("track.toggle_arm", {}, 0).result == DispatchResult::Ok);
    CHECK(rig.command("transport.record", {}, 0).result == DispatchResult::Ok);
    const UnusedMediaReport during = rig.scan();
    CHECK(during.refusal == UnusedMediaRefusal::Recording && during.entries.empty());
    CHECK(rig.refusal_of(rig.remove(report.token, {0})).reason == UnusedMediaRefusal::Recording);
    CHECK(rig.refusal_of(rig.command(kCommandPurgeTrash, "trash.purge=1\nbatch=a\n")).reason ==
          UnusedMediaRefusal::Recording);
    CHECK(rig.command("transport.stop", {}, 0).result == DispatchResult::Ok);

    FakeEngine::Config cfg = opted_in();
    cfg.unused_busy = true;
    Rig busy(cfg);
    CHECK(busy.scan().refusal == UnusedMediaRefusal::Busy);
    CHECK(busy.refusal_of(busy.command(kCommandRestoreTrash, "a")).reason ==
          UnusedMediaRefusal::Busy);
}

void a_restore_conflict_moves_nothing() {
    Rig rig(opted_in());
    UnusedMediaReport report = rig.scan();
    const CommandReply r = rig.remove(report.token, {0});
    UnusedMediaRemoved removed;
    std::string why;
    CHECK(decode_unused_media_removed(r.message, removed, why));
    // A file of that name came back meanwhile (the fake's folder is its list).
    rig.engine.add_unused_media(sample_entries()[0]);
    const UnusedMediaRefusalInfo info =
        rig.refusal_of(rig.command(kCommandRestoreTrash, removed.batch));
    CHECK(info.reason == UnusedMediaRefusal::RestoreConflict && info.file == "Audio Files/Vox_03.wav");
    CHECK(rig.trash().batches.size() == 1 && rig.trash().batches[0].files == 1);
}

void an_io_error_keeps_what_was_done() {
    FakeEngine::Config cfg = opted_in();
    cfg.unused_io_fail_path = "Rendered/Bus 1.wav";
    Rig rig(cfg);
    const UnusedMediaReport report = rig.scan();
    const UnusedMediaRefusalInfo info = rig.refusal_of(rig.remove(report.token, {0, 1, 2, 3}));
    CHECK(info.reason == UnusedMediaRefusal::IoError && info.file == "Rendered/Bus 1.wav" &&
          info.done == 2 && !info.batch.empty());
    const TrashList list = rig.trash();
    CHECK(list.batches.size() == 1 && list.batches[0].name == info.batch &&
          list.batches[0].files == 2);
    CHECK(rig.scan().entries.size() == 2);
}

void overflow_and_odd_names_are_counted() {
    FakeEngine::Config cfg = opted_in();
    cfg.unused_media.clear();
    for (std::size_t i = 0; i < kMaxUnusedEntries + 3; ++i) {
        cfg.unused_media.push_back({"Audio Files/" + std::string(120, 't') + std::to_string(i) +
                                        ".wav",
                                    10, UnusedMediaKind::Take, i});
    }
    cfg.unused_media.push_back({"Audio Files/odd\nname.wav", 10, UnusedMediaKind::Take, 0});
    Rig rig(cfg);
    std::size_t pages = 0;
    const UnusedMediaReport report = rig.scan(&pages);
    CHECK(report.entries.size() == kMaxUnusedEntries && report.more == 3 &&
          report.unlisted == 1 && pages > 1);
    std::vector<uint64_t> every_other;
    for (uint64_t i = 0; i < kMaxUnusedEntries; i += 2) every_other.push_back(i);
    const CommandReply r = rig.remove(report.token, every_other);
    UnusedMediaRemoved removed;
    std::string why;
    CHECK(r.result == DispatchResult::Ok && decode_unused_media_removed(r.message, removed, why) &&
          removed.files == kMaxUnusedEntries / 2);
}

void a_full_trash_refuses_the_next_remove() {
    FakeEngine::Config cfg = opted_in();
    cfg.unused_media.clear();
    for (std::size_t i = 0; i <= kMaxTrashBatches; ++i) {
        cfg.unused_media.push_back({"Audio Files/t" + std::to_string(i) + ".wav", 1,
                                    UnusedMediaKind::Take, 0});
    }
    Rig rig(cfg);
    for (std::size_t i = 0; i < kMaxTrashBatches; ++i) {
        CHECK(rig.remove(rig.scan().token, {0}).result == DispatchResult::Ok);
    }
    CHECK(rig.trash().batches.size() == kMaxTrashBatches);
    CHECK(rig.refusal_of(rig.remove(rig.scan().token, {0})).reason ==
          UnusedMediaRefusal::TrashFull);
}

void an_unparsable_session_refuses_the_scan() {
    FakeEngine::Config cfg = opted_in();
    cfg.unused_scan_refusal = {UnusedMediaRefusal::UnparsableSession, "Old Mix.sonora", {}, 0};
    Rig rig(cfg);
    const UnusedMediaReport report = rig.scan();
    CHECK(report.refusal == UnusedMediaRefusal::UnparsableSession && report.entries.empty() &&
          report.refused_file == "Old Mix.sonora");
}

}  // namespace

int main() {
    without_the_capability_it_is_not_implemented();
    scan_remove_restore_purge();
    a_model_change_makes_the_token_stale();
    refused_while_recording_or_busy();
    a_restore_conflict_moves_nothing();
    an_io_error_keeps_what_was_done();
    overflow_and_odd_names_are_counted();
    a_full_trash_refuses_the_next_remove();
    an_unparsable_session_refuses_the_scan();
    if (failures != 0) {
        std::fprintf(stderr, "api_unused_media_fake: %d failed\n", failures);
        return 1;
    }
    std::printf("api_unused_media_fake: passed\n");
    return 0;
}
