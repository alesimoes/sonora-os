// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Listen on Phone window's QR encoder (ADR-0361) against known answers:
// the error correction of the standard's worked "HELLO WORLD" block, the
// published format and version bit strings, and the structure every reader
// looks for (finders, timing, the dark module, both copies of the format
// bits) in the code for an address as sonora-phone prints it.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "qr_code.h"

using namespace sonora::ui;

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

namespace {

void reed_solomon_matches_the_worked_example() {
    // "HELLO WORLD", version 1-Q: 13 data codewords, 13 of error correction.
    const std::vector<uint8_t> data = {32, 91, 11, 120, 209, 114, 220, 77, 67, 64, 236, 17, 236};
    const std::vector<uint8_t> ecc = {168, 72, 22, 82, 217, 54, 156, 0, 46, 15, 180, 122, 16};
    CHECK(qr_reed_solomon(data, 13) == ecc);
}

void format_and_version_bits_match_the_tables() {
    CHECK(qr_format_bits_m(0) == 0x5412);   // 101010000010010
    CHECK(qr_format_bits_m(1) == 0x5125);   // 101000100100101
    CHECK(qr_format_bits_m(7) == 0x4AA0);   // 100101010100000
    CHECK(qr_version_bits(7) == 0x07C94);   // 000111110010010100
}

bool finder_at(const QrCode& q, int left, int top) {
    for (int dy = 0; dy < 7; ++dy) {
        for (int dx = 0; dx < 7; ++dx) {
            const int ring = std::max(std::abs(dx - 3), std::abs(dy - 3));
            if (q.at(left + dx, top + dy) != (ring != 2)) return false;
        }
    }
    return true;
}

uint32_t read_format(const QrCode& q, bool second) {
    uint32_t bits = 0;
    const auto put = [&bits](int i, bool b) { bits |= static_cast<uint32_t>(b) << i; };
    if (!second) {
        for (int i = 0; i <= 5; ++i) put(i, q.at(8, i));
        put(6, q.at(8, 7));
        put(7, q.at(8, 8));
        put(8, q.at(7, 8));
        for (int i = 9; i < 15; ++i) put(i, q.at(14 - i, 8));
    } else {
        for (int i = 0; i < 8; ++i) put(i, q.at(q.size - 1 - i, 8));
        for (int i = 8; i < 15; ++i) put(i, q.at(8, q.size - 15 + i));
    }
    return bits;
}

void an_address_encodes_with_the_marks_a_reader_needs() {
    const std::string url = "http://192.168.100.200:8737/0123456789abcdef0123456789abcdef";   // 28 + 32
    CHECK(url.size() == 60);
    QrCode q;
    CHECK(qr_encode(url, q));
    CHECK(q.version == 4 && q.size == 33);
    CHECK(q.dark.size() == 33u * 33u);
    CHECK(q.mask >= 0 && q.mask < 8);
    CHECK(finder_at(q, 0, 0) && finder_at(q, q.size - 7, 0) && finder_at(q, 0, q.size - 7));
    for (int i = 8; i < q.size - 8; ++i) {
        CHECK(q.at(i, 6) == (i % 2 == 0));
        CHECK(q.at(6, i) == (i % 2 == 0));
    }
    CHECK(q.at(8, q.size - 8));
    CHECK(read_format(q, false) == qr_format_bits_m(q.mask));
    CHECK(read_format(q, true) == qr_format_bits_m(q.mask));
    // The single alignment pattern of version 4, centred at (26, 26).
    CHECK(q.at(26, 26) && !q.at(25, 26) && q.at(24, 26));

    QrCode again;
    CHECK(qr_encode(url, again) && again.dark == q.dark);   // the same text, the same code

    QrCode small;
    CHECK(qr_encode("http://10.0.0.2:8737/x", small) && small.version == 2);
    QrCode too_long;
    CHECK(!qr_encode(std::string(300, 'a'), too_long));
}

}  // namespace

int main() {
    reed_solomon_matches_the_worked_example();
    format_and_version_bits_match_the_tables();
    an_address_encodes_with_the_marks_a_reader_needs();
    if (failures != 0) return 1;
    std::printf("ui qr code: ok\n");
    return 0;
}
