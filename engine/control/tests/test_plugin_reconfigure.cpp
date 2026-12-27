// SPDX-License-Identifier: GPL-3.0-or-later
//
// ADR-0237, amendment of 2026-12-27, without a host: which parameters a
// descriptor flags as reconfiguring, and when a changed one is applied.
#include <cstdio>
#include <string>
#include <vector>

#include "../src/plugin_reconfigure.h"

using namespace sonora;

namespace {

int failures = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++failures;                                                          \
        }                                                                        \
    } while (0)

plugin::probe::Param param(const char* key, const char* name) {
    plugin::probe::Param p;
    p.key = key;
    p.name = name;
    return p;
}

void flags() {
    const std::string text = R"({"params":[
        {"id":"drive","name":"Drive","reconfigures":false},
        {"id":"quality","name":"Quality","reconfigures":true},
        {"id":"lookahead","name":"Look-ahead","reconfigures":true},
        {"id":"gone","name":"Gone","reconfigures":true}]})";
    using Indices = std::vector<uint32_t>;
    CHECK(reconfiguring_params(text, {param("drive", "Drive"), param("quality", "Quality"),
                                      param("lookahead", "Look-ahead")}) == (Indices{1, 2}));
    // A VST3 key is a number: matched by name.
    CHECK(reconfiguring_params(text, {param("0", "Drive"), param("1", "Look-ahead")}) == (Indices{1}));
    CHECK(reconfiguring_params("", {param("quality", "Quality")}).empty());
    CHECK(reconfiguring_params("{not json", {param("quality", "Quality")}).empty());
    CHECK(reconfiguring_params(R"({"params":[{"id":"quality","reconfigures":1}]})", {param("quality", "Quality")})
              .empty());
}

void settles() {
    using Values = ReconfigureGate::Values;
    ReconfigureGate g;
    const Values was{0.f};
    CHECK(!g.due(was, was, 1000));
    // A drag: another value every 50 ms is never applied on the way.
    uint64_t now = 1000;
    for (int i = 1; i <= 20; ++i, now += 50) CHECK(!g.due(was, Values{float(i)}, now));
    const Values last{20.f};
    now -= 50;  // when the last one arrived
    CHECK(g.waiting(was, last));
    CHECK(!g.due(was, last, now + ReconfigureGate::kSettleMs - 1));
    CHECK(g.due(was, last, now + ReconfigureGate::kSettleMs));
    // Put off (a take), it waits its whole time again.
    g.restart();
    CHECK(!g.due(was, last, now + 1000));
    CHECK(!g.due(was, last, now + 1000 + ReconfigureGate::kSettleMs - 1));
    CHECK(g.due(was, last, now + 1000 + ReconfigureGate::kSettleMs));
    // Undone before it was applied: nothing to do.
    CHECK(!g.due(was, was, now + 5000) && !g.waiting(was, was));
}

void a_failed_value_is_not_tried_again() {
    using Values = ReconfigureGate::Values;
    ReconfigureGate g;
    const Values was{0.f}, bad{1.f}, other{2.f};
    CHECK(!g.due(was, bad, 0));
    CHECK(g.due(was, bad, 200));
    g.fail(bad);
    CHECK(!g.waiting(was, bad));
    CHECK(!g.due(was, bad, 1000) && !g.due(was, bad, 2000));
    CHECK(!g.due(was, other, 3000));
    CHECK(g.due(was, other, 3200));
    g.reset();
    CHECK(g.waiting(was, bad));
}

}  // namespace

int main() {
    flags();
    settles();
    a_failed_value_is_not_tried_again();
    if (failures == 0) std::printf("plugin reconfigure: ok\n");
    return failures == 0 ? 0 : 1;
}
