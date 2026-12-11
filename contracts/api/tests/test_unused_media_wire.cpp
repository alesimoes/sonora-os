// SPDX-License-Identifier: GPL-3.0-or-later
//
// Remove unused audio (ADR-0358, protocol 121), the texts: page, page
// request, remove, removed, refusal, trash list and purge round-trip and
// refuse what this version does not write; every text stays within
// wire::kMaxText at the caps (10000 files read in pages, a remove of every
// other file); overflow past the caps is counted, never dropped. The
// FakeEngine side is test_unused_media_fake.cpp.
#include <cstdio>
#include <string>

#include "sonora/api/messages.h"
#include "sonora/api/unused_media.h"
#include "sonora/api/wire.h"

using namespace sonora::api;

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
    r.more = 2;
    r.unlisted = 1;
    return r;
}

UnusedMediaReport big_report(std::size_t n) {
    UnusedMediaReport r;
    r.token = 5;
    for (std::size_t i = 0; i < n; ++i) {
        // Long names, so a page holds far fewer than the cap.
        r.entries.push_back({"Audio Files/" + std::string(180, 'x') + "_" + std::to_string(i) +
                                 ".wav",
                             1000 + i, UnusedMediaKind::Take, 1795600000000ull + i});
        r.total_bytes += 1000 + i;
    }
    return r;
}

// Rebuilds the report page by page as the interface does.
bool read_all(const UnusedMediaReport& r, UnusedMediaReport& out, std::size_t& pages) {
    std::string why;
    pages = 0;
    out = UnusedMediaReport{};
    UnusedMediaPage page;
    do {
        const std::string text = encode_unused_media_page(r, out.entries.size());
        if (text.size() > wire::kMaxText) return false;
        if (!decode_unused_media_page(text, page, why)) return false;
        if (!append_unused_media_page(out, page, why)) return false;
        ++pages;
    } while (out.entries.size() < page.count);
    return true;
}

void version() { CHECK(kProtocolVersion == 122); }

void round_trips() {
    std::string why;
    const UnusedMediaReport report = sample_report();
    CHECK(validate_unused_media_report(report).empty());
    UnusedMediaReport back;
    std::size_t pages = 0;
    CHECK(read_all(report, back, pages) && back == report && pages == 1);

    UnusedMediaReport refused;
    refused.refusal = UnusedMediaRefusal::UnparsableSession;
    refused.refused_file = "Session File Backups/A.bak.003.sonora";
    UnusedMediaPage page;
    CHECK(decode_unused_media_page(encode_unused_media_page(refused, 0), page, why));
    CHECK(append_unused_media_page(back, page, why) && back == refused);

    const UnusedMediaPageRequest q{77, 3};
    UnusedMediaPageRequest qback;
    CHECK(decode_unused_media_page_request(encode_unused_media_page_request(q), qback, why) &&
          qback.token == 77 && qback.from == 3);

    const UnusedMediaRemove remove{77, {{0, 1}, {2, 4}}};
    CHECK(encode_unused_media_remove(remove) == "unused.remove=1\ntoken=77\nranges=0,2-4\n");
    UnusedMediaRemove rback;
    CHECK(decode_unused_media_remove(encode_unused_media_remove(remove), rback, why) &&
          rback == remove);
    CHECK(unused_media_ranges({0, 2, 3}) == remove.ranges);

    const UnusedMediaRemoved removed{"2026-12-07-1630", 3, 1257};
    UnusedMediaRemoved dback;
    CHECK(decode_unused_media_removed(encode_unused_media_removed(removed), dback, why) &&
          dback == removed);

    const UnusedMediaRefusalInfo io{UnusedMediaRefusal::IoError, "Audio Files/Vox_03.wav",
                                    "2026-12-07-1630", 2};
    UnusedMediaRefusalInfo iback;
    CHECK(decode_unused_media_refusal(encode_unused_media_refusal(io), iback, why) && iback == io);
    CHECK(unused_media_refusal_words(io).find("Vox_03.wav") != std::string::npos);

    const TrashList list{{{"2026-12-07-1630", 1795600000000ull, 3, 1257},
                          {"2026-12-07-1630-2", 1795600060000ull, 1, 3}}};
    TrashList lback;
    CHECK(decode_trash_list(encode_trash_list(list), lback, why) && lback == list);
    CHECK(decode_trash_list(encode_trash_list(TrashList{}), lback, why) && lback.batches.empty());

    const TrashPurge purge{{"2026-12-07-1630", "2026-12-07-1630-2"}};
    TrashPurge pback;
    CHECK(decode_trash_purge(encode_trash_purge(purge), pback, why) && pback == purge);

    // A later format adds keys this decoder skips.
    std::string later = encode_unused_media_page(report, 0);
    later.replace(0, std::string("unused.page=1").size(), "unused.page=2");
    CHECK(decode_unused_media_page(later + "scanned_ms=4\n", page, why) && page.count == 4);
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
    UnusedMediaReport refused;
    refused.refusal = UnusedMediaRefusal::UnparsableSession;
    CHECK(!validate_unused_media_report(refused).empty());   // names no file

    UnusedMediaPage page;
    const std::string head = "unused.page=1\ntoken=1\ncount=1\nfrom=0\ntotal=0\nrefusal=none\n";
    CHECK(decode_unused_media_page(head, page, why));   // header only: count says one more
    CHECK(!decode_unused_media_page("unused.page=1\ntoken=1\n", page, why));
    CHECK(!decode_unused_media_page(head + "token=1\n", page, why));
    CHECK(!decode_unused_media_page(head + "entry=take\t0\t0\n", page, why));
    CHECK(!decode_unused_media_page(head + "entry=take\t0\t0\t../x.wav\n", page, why));
    CHECK(!decode_unused_media_page(head + "entry=take\t0\t0\ta.wav\nentry=take\t0\t0\tb.wav\n",
                                    page, why));   // more than count
    CHECK(!decode_unused_media_page(
        "unused.page=1\ntoken=1\ncount=0\nfrom=0\ntotal=0\nrefusal=gone\n", page, why));
    CHECK(!decode_unused_media_page(
        "unused.page=1\ntoken=1\ncount=0\nfrom=0\ntotal=0\nrefusal=busy\n", page, why));
    CHECK(!decode_unused_media_page("unused.remove=1\ntoken=1\n", page, why));

    // A page out of order, or of another report, is not appended.
    UnusedMediaReport built;
    UnusedMediaPage p0;
    CHECK(decode_unused_media_page(encode_unused_media_page(sample_report(), 0), p0, why));
    CHECK(append_unused_media_page(built, p0, why));
    UnusedMediaPage again = p0;
    again.from = 2;
    CHECK(!append_unused_media_page(built, again, why));

    UnusedMediaRemove rm;
    CHECK(!decode_unused_media_remove("unused.remove=1\ntoken=5\nranges=\n", rm, why));
    CHECK(!decode_unused_media_remove("unused.remove=1\nranges=1\n", rm, why));
    CHECK(!decode_unused_media_remove("unused.remove=1\ntoken=5\nranges=3,1\n", rm, why));
    CHECK(!decode_unused_media_remove("unused.remove=1\ntoken=5\nranges=1-3,3\n", rm, why));
    CHECK(!decode_unused_media_remove("unused.remove=1\ntoken=5\nranges=4-4\n", rm, why));
    CHECK(!decode_unused_media_remove("unused.remove=1\ntoken=5\nranges=10000\n", rm, why));

    UnusedMediaRefusalInfo info;
    CHECK(!decode_unused_media_refusal("unused.refusal=1\nreason=none\n", info, why));
    TrashList list;
    CHECK(!decode_trash_list("trash.list=1\nbatch=Bad Name\t0\t1\t1\n", list, why));
    CHECK(!decode_trash_list("trash.list=1\nbatch=a\t0\t1\t1\nbatch=a\t0\t1\t1\n", list, why));

    // Purge names what the operator confirmed: never empty, never a
    // wildcard, never a name that is not a batch's.
    TrashPurge purge;
    CHECK(!decode_trash_purge("trash.purge=1\n", purge, why));
    CHECK(!decode_trash_purge("trash.purge=1\nbatch=*\n", purge, why));
    CHECK(!decode_trash_purge("trash.purge=1\nbatch=../x\n", purge, why));
    CHECK(!decode_trash_purge("trash.purge=1\nbatch=a\nbatch=a\n", purge, why));
    CHECK(!is_trash_batch_name("") && !is_trash_batch_name("*") && !is_trash_batch_name("-a") &&
          !is_trash_batch_name("A") && is_trash_batch_name("2026-12-07-1630-2"));
}

void ten_thousand_files_fit_the_wire() {
    const UnusedMediaReport r = big_report(kMaxUnusedEntries);
    CHECK(validate_unused_media_report(r).empty());
    UnusedMediaReport back;
    std::size_t pages = 0;
    CHECK(read_all(r, back, pages) && back == r);
    CHECK(pages > 1);

    // The widest remove: every other entry, as single indices.
    std::vector<uint64_t> every_other;
    for (uint64_t i = 0; i < kMaxUnusedEntries; i += 2) every_other.push_back(i);
    const UnusedMediaRemove remove{5, unused_media_ranges(every_other)};
    const std::string text = encode_unused_media_remove(remove);
    CHECK(text.size() <= wire::kMaxText);
    UnusedMediaRemove rm;
    std::string why;
    CHECK(decode_unused_media_remove(text, rm, why) && rm == remove);

    // The reply crosses the wire codec intact.
    CommandReply reply;
    reply.seq = 1;
    reply.message = encode_unused_media_page(r, 0);
    std::string bytes, error;
    wire::encode(reply, bytes);
    CommandReply got;
    CHECK(wire::decode(bytes, got, error) && got.message == reply.message);

    // So does the widest trash list.
    TrashList list;
    for (std::size_t i = 0; i < kMaxTrashBatches; ++i) {
        list.batches.push_back({"2026-12-07-1630-" + std::to_string(i), UINT64_MAX, UINT64_MAX,
                                UINT64_MAX});
    }
    CHECK(encode_trash_list(list).size() <= wire::kMaxText);
    TrashPurge purge;
    for (const TrashBatch& b : list.batches) purge.batches.push_back(b.name);
    CHECK(encode_trash_purge(purge).size() <= wire::kMaxText);
}

void crosses_the_wire() {
    CommandRequest r;
    r.seq = 3;
    r.command = kCommandRemoveUnusedMedia;
    r.target = -1;
    r.argument = encode_unused_media_remove({9, {{0, 1}}});
    std::string bytes, error;
    wire::encode(r, bytes);
    CommandRequest back;
    CHECK(wire::decode(bytes, back, error));
    UnusedMediaRemove rm;
    CHECK(back.command == kCommandRemoveUnusedMedia &&
          decode_unused_media_remove(back.argument, rm, error) && rm.token == 9);
}

}  // namespace

int main() {
    version();
    round_trips();
    refusals();
    ten_thousand_files_fit_the_wire();
    crosses_the_wire();
    if (failures != 0) {
        std::fprintf(stderr, "api_unused_media: %d failed\n", failures);
        return 1;
    }
    std::printf("api_unused_media: passed\n");
    return 0;
}
