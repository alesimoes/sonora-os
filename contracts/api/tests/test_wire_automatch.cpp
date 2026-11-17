// SPDX-License-Identifier: GPL-3.0-or-later
// SetAutomatchMs (ADR-0233, protocol 72): the time round-trips at the range's
// ends and default, a time out of range is refused by both halves with the
// reason, a malformed message is refused, and the fake engine keeps the last
// accepted time through a refusal.
#include <cstdio>
#include <string>

#include "sonora/api/automatch.h"
#include "sonora/api/fake_automatch.h"

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                        \
        }                                                                    \
    } while (0)

using namespace sonora::api;

namespace {

// The bytes an older or hostile peer could send: the encoder never makes them.
std::string raw(uint8_t type, uint32_t ms) {
    std::string s(1, static_cast<char>(type));
    for (int i = 0; i < 4; ++i) s.push_back(static_cast<char>((ms >> (8 * i)) & 0xFF));
    return s;
}

int round_trip() {
    for (uint32_t ms : {kAutomatchMinMs, kAutomatchDefaultMs, uint32_t{1234}, kAutomatchMaxMs}) {
        std::string bytes;
        std::string error;
        CHECK(wire::encode(SetAutomatchMs{ms}, bytes, error));
        CHECK(error.empty());
        CHECK(bytes.size() == wire::kSetAutomatchMsBytes);
        CHECK(bytes == raw(wire::kSetAutomatchMsType, ms));
        SetAutomatchMs back{0};
        CHECK(wire::decode(bytes, back, error));
        CHECK(back.ms == ms);
    }
    CHECK(SetAutomatchMs{}.ms == 250);
    return 0;
}

int out_of_range() {
    for (uint32_t ms : {uint32_t{0}, kAutomatchMinMs - 1, kAutomatchMaxMs + 1, uint32_t{0xFFFFFFFF}}) {
        std::string bytes = "untouched";
        std::string error;
        CHECK(!wire::encode(SetAutomatchMs{ms}, bytes, error));
        CHECK(bytes == "untouched");
        CHECK(error.find("10 to 5000 ms") != std::string::npos);

        SetAutomatchMs back{777};
        error.clear();
        CHECK(!wire::decode(raw(wire::kSetAutomatchMsType, ms), back, error));
        CHECK(back.ms == 777);
        CHECK(error.find(std::to_string(ms)) != std::string::npos);
    }
    return 0;
}

int malformed() {
    const std::string good = raw(wire::kSetAutomatchMsType, 300);
    for (const std::string& bad :
         {std::string(), good.substr(0, 4), good + '\0', raw(static_cast<uint8_t>(wire::kSetAutomatchMsType - 1), 300),
          raw(2, 300)}) {
        SetAutomatchMs back{777};
        std::string error;
        CHECK(!wire::decode(bad, back, error));
        CHECK(!error.empty());
        CHECK(back.ms == 777);
    }
    return 0;
}

int fake_engine_stores() {
    FakeAutomatchStore store;
    CHECK(store.ms() == kAutomatchDefaultMs);
    std::string bytes;
    std::string error;
    CHECK(wire::encode(SetAutomatchMs{40}, bytes, error));
    CHECK(store.apply(bytes, error));
    CHECK(store.ms() == 40 && store.applied() == 1);

    // A refused value names the reason and keeps the old time.
    error.clear();
    CHECK(!store.apply(raw(wire::kSetAutomatchMsType, 6000), error));
    CHECK(!error.empty());
    CHECK(store.ms() == 40 && store.refused() == 1);

    CHECK(FakeAutomatchStore(1000).ms() == 1000);
    CHECK(FakeAutomatchStore(5).ms() == kAutomatchDefaultMs);
    return 0;
}

}  // namespace

int main() {
    CHECK(kAutomatchProtocolVersion == 72);
    CHECK(wire::kSetAutomatchMsType == 13);
    if (round_trip() != 0) return 1;
    if (out_of_range() != 0) return 1;
    if (malformed() != 0) return 1;
    if (fake_engine_stores() != 0) return 1;
    std::puts("api_wire_automatch: ok");
    return 0;
}
