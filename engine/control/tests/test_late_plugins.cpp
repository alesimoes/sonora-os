// SPDX-License-Identifier: GPL-3.0-or-later
//
// Late plug-in blocks were counted by the plug-in client and shown nowhere
// (2026-12-27 mixer and recording review, item 2). What is counted: blocks
// that came late while rolling, over host restarts, not a host's start; and
// what is said: once per roll, the worst strip first.
#include <cstdio>
#include <string>
#include <vector>

#include "sonora/late_plugins.h"

#define CHECK(cond)                                                      \
    do {                                                                 \
        if (!(cond)) {                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, \
                         #cond);                                         \
            return 1;                                                    \
        }                                                                \
    } while (0)

namespace {

using sonora::LateChain;
using sonora::LatePluginWatch;

int test_counts_while_rolling() {
    LatePluginWatch w;
    w.sample(false, {{10, 5}});
    w.sample(false, {{10, 9}});
    CHECK(w.total() == 0 && w.take_roll().empty());
    // First seen mid-roll: what it had is its host's start.
    w.sample(true, {{10, 9}, {20, 3}});
    CHECK(w.total() == 0);
    w.sample(true, {{10, 11}, {20, 4}});
    CHECK(w.total() == 3 && w.take_roll().empty());
    // A new host counts from 0.
    w.sample(true, {{10, 11}, {20, 2}});
    CHECK(w.total() == 5);
    // The turn that sees the stop still counts.
    w.sample(false, {{10, 12}, {20, 2}});
    CHECK(w.total() == 6);
    const std::vector<LateChain> late = w.take_roll();
    CHECK(late.size() == 2);
    CHECK(late[0].strip == 10 && late[0].blocks == 3);
    CHECK(late[1].strip == 20 && late[1].blocks == 3);
    CHECK(w.take_roll().empty());
    w.sample(false, {{10, 40}});
    CHECK(w.total() == 6 && w.take_roll().empty());
    return 0;
}

int test_another_session_starts_over() {
    LatePluginWatch w;
    w.sample(true, {{10, 0}});
    w.sample(true, {{10, 2}});
    w.forget();
    w.sample(true, {{10, 50}});
    CHECK(w.total() == 2);
    w.sample(false, {{10, 50}});
    CHECK(w.take_roll().empty());
    return 0;
}

int test_notice() {
    CHECK(sonora::late_plugins_notice({}).empty());
    const std::string one = sonora::late_plugins_notice({{"Drum Bus", 12}, {"Master", 1}});
    CHECK(one.find("\"Drum Bus\" 12 blocks, \"Master\" 1 block.") != std::string::npos);
    const std::string many =
        sonora::late_plugins_notice({{"a", 6}, {"b", 5}, {"c", 4}, {"d", 3}, {"e", 2}});
    CHECK(many.find("\"d\" 3 blocks and 1 more strip.") != std::string::npos);
    return 0;
}

}  // namespace

int main() {
    if (test_counts_while_rolling() != 0) return 1;
    if (test_another_session_starts_over() != 0) return 1;
    if (test_notice() != 0) return 1;
    std::printf("late_plugins: ok\n");
    return 0;
}
