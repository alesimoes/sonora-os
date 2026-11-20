// SPDX-License-Identifier: GPL-3.0-or-later
//
// RelinkSource (ADR-0301): a source's path rewritten outside edit undo, its
// own inverse, its refusals, and its bytes through the op codec.
#include "model_test.h"
#include "sonora/model/op_codec.h"

using namespace model_test;

namespace {

const Source* source_of(const Snapshot& s, Id id) {
    for (const Source& src : s.sources->sources) {
        if (src.id == id) return &src;
    }
    return nullptr;
}

bool refused(History& h, const Operation& op, const char* says) {
    const Snapshot before = h.current();
    std::string error;
    if (h.apply(op, error)) {
        std::fprintf(stderr, "  applied, expected \"%s\"\n", says);
        return false;
    }
    return mentions(error, says) && h.current() == before;
}

int test_relink_and_back() {
    History h(new_session(settings()));
    Ids ids(h.current());
    const AddSource kick = add_source(ids, 48000);
    CHECK_APPLY(h, kick);
    const RelinkSource relink{kick.source.id, "Audio Files/Kick_01.wav"};
    CHECK(!is_undoable(relink));
    const std::size_t depth = h.undo_depth();
    CHECK_APPLY(h, relink);
    CHECK(h.undo_depth() == depth);
    const Source* now = source_of(h.current(), kick.source.id);
    CHECK(now != nullptr && now->path == "Audio Files/Kick_01.wav");
    CHECK(now->length == kick.source.length && now->channels == kick.source.channels);
    CHECK(invariants_hold(h.current()));

    // Its own inverse: the previous path sent back restores the source.
    CHECK_APPLY(h, (RelinkSource{kick.source.id, kick.source.path}));
    CHECK(*source_of(h.current(), kick.source.id) == kick.source);
    // The same path again is accepted and changes nothing.
    const auto pool = h.current().sources;
    CHECK_APPLY(h, (RelinkSource{kick.source.id, kick.source.path}));
    CHECK(*h.current().sources == *pool);
    return 0;
}

int test_refusals() {
    History h(new_session(settings()));
    Ids ids(h.current());
    const AddSource a = add_source(ids, 48000);
    const AddSource b = add_source(ids, 48000);
    CHECK_APPLY(h, a);
    CHECK_APPLY(h, b);
    CHECK(refused(h, RelinkSource{99, "Audio Files/x.wav"}, "does not exist"));
    CHECK(refused(h, RelinkSource{a.source.id, b.source.path}, "already source"));
    CHECK(refused(h, RelinkSource{a.source.id, "/home/x.wav"}, "absolute"));
    CHECK(refused(h, RelinkSource{a.source.id, "../x.wav"}, "\"..\""));
    CHECK(refused(h, RelinkSource{a.source.id, ""}, "empty"));
    return 0;
}

int test_codec() {
    const Operation op{RelinkSource{7, "Audio Files/Kick 01 \xC3\xA9.wav"}};
    std::string bytes, error;
    CHECK(encode_operation(op, bytes, error));
    Operation back;
    CHECK(decode_operation(bytes, back, error));
    const auto* r = get_if<RelinkSource>(&back);
    CHECK(r != nullptr && r->source == 7 && r->path == "Audio Files/Kick 01 \xC3\xA9.wav");
    CHECK(std::string(operation_name(back)) == "RelinkSource");
    Operation bad;
    CHECK(!decode_operation(R"({"op": "RelinkSource", "source": 7})", bad, error));
    CHECK(mentions(error, "path"));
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
    t(test_relink_and_back);
    t(test_refusals);
    t(test_codec);
    if (failed != 0) {
        std::fprintf(stderr, "model_relink_source: %d of %d failed\n", failed, run);
        return 1;
    }
    std::printf("model_relink_source: %d passed\n", run);
    return 0;
}
