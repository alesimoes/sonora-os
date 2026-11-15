// SPDX-License-Identifier: GPL-3.0-or-later
//
// The AutoMatch time applied live (ADR-0233): a Touch glide's length follows
// the last accepted SetAutomatchMs (100 ms then 1000 ms at 48 kHz), a time out
// of range is refused and the old one kept, the range and default agree with
// SessionConfig's, and reading it on the audio thread touches no heap.
#define PLAYBACK_TEST_COUNT_HEAP 1
#include "playback_test.h"

#include <cstdint>
#include <cstdio>

#include "sonora/session.h"
#include "sonora/touch_return_setting.h"

namespace {

using sonora::SessionConfig;
using sonora::TouchReturnSetting;

static_assert(TouchReturnSetting::kMinMs == SessionConfig::kMinTouchReturnMs, "range drifted");
static_assert(TouchReturnSetting::kMaxMs == SessionConfig::kMaxTouchReturnMs, "range drifted");
static_assert(TouchReturnSetting::kDefaultMs == 250, "Pro Tools' default");

int test_glide_follows_the_message() {
    TouchReturnSetting setting;
    CHECK(setting.frames(48000) == 12000);
    CHECK(setting.set(100));
    CHECK(setting.frames(48000) == 4800);
    CHECK(setting.set(1000));
    CHECK(setting.frames(48000) == 48000);
    CHECK(setting.frames(44100) == 44100);
    return 0;
}

int test_refusal_keeps_the_old_time() {
    TouchReturnSetting setting(100);
    CHECK(!setting.set(9));
    CHECK(!setting.set(5001));
    CHECK(!setting.set(0));
    CHECK(setting.ms() == 100);
    CHECK(setting.set(10));
    CHECK(setting.set(5000));
    CHECK(setting.ms() == 5000);
    // 5000 ms at 768 kHz: the product overflows 32 bits, the result does not.
    CHECK(setting.frames(768000) == 3840000u);
    const TouchReturnSetting refused(7);
    CHECK(refused.ms() == TouchReturnSetting::kDefaultMs);
    return 0;
}

int test_audio_thread_read_is_heap_free() {
    TouchReturnSetting setting(1000);
    playback_test::reset_heap_counts();
    playback_test::t_counting = true;
    uint64_t sum = 0;
    for (int i = 0; i < 1000; ++i) sum += setting.frames(48000);
    playback_test::t_counting = false;
    CHECK(sum == 48000ull * 1000);
    CHECK(playback_test::heap_untouched());
    return 0;
}

}  // namespace

int main() {
    if (test_glide_follows_the_message() != 0) return 1;
    if (test_refusal_keeps_the_old_time() != 0) return 1;
    if (test_audio_thread_read_is_heap_free() != 0) return 1;
    std::printf("automatch_live: ok\n");
    return 0;
}
