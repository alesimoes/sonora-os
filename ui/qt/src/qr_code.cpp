// SPDX-License-Identifier: GPL-3.0-or-later
#include "qr_code.h"

#include <algorithm>
#include <climits>
#include <cstdlib>

namespace sonora::ui {

namespace {

// Level M per version (ISO/IEC 18004 table 9): codewords in all, error
// correction codewords per block, and the two groups of data blocks.
struct Blocks {
    int ecc;
    int g1_blocks;
    int g1_data;
    int g2_blocks;
    int g2_data;
};
constexpr int kMaxVersion = 10;
constexpr Blocks kLevelM[kMaxVersion + 1] = {
    {0, 0, 0, 0, 0},    {10, 1, 16, 0, 0}, {16, 1, 28, 0, 0}, {26, 1, 44, 0, 0},
    {18, 2, 32, 0, 0},  {24, 2, 43, 0, 0}, {16, 4, 27, 0, 0}, {18, 4, 31, 0, 0},
    {22, 2, 38, 2, 39}, {22, 3, 36, 2, 37}, {26, 4, 43, 1, 44},
};
// Alignment pattern centres (annex E).
const std::vector<int> kAlignment[kMaxVersion + 1] = {
    {}, {}, {6, 18}, {6, 22}, {6, 26}, {6, 30}, {6, 34}, {6, 22, 38}, {6, 24, 42}, {6, 26, 46}, {6, 28, 50},
};

int data_codewords(int version) {
    const Blocks& b = kLevelM[version];
    return b.g1_blocks * b.g1_data + b.g2_blocks * b.g2_data;
}

uint8_t gf_multiply(uint8_t x, uint8_t y) {
    int z = 0;
    for (int i = 7; i >= 0; --i) {
        z = (z << 1) ^ ((z >> 7) * 0x11D);
        z ^= ((y >> i) & 1) * x;
    }
    return static_cast<uint8_t>(z);
}

std::vector<uint8_t> rs_divisor(int degree) {
    std::vector<uint8_t> d(static_cast<std::size_t>(degree), 0);
    d.back() = 1;
    uint8_t root = 1;
    for (int i = 0; i < degree; ++i) {
        for (std::size_t j = 0; j < d.size(); ++j) {
            d[j] = gf_multiply(d[j], root);
            if (j + 1 < d.size()) d[j] ^= d[j + 1];
        }
        root = gf_multiply(root, 0x02);
    }
    return d;
}

class Bits {
public:
    void put(uint32_t value, int count) {
        for (int i = count - 1; i >= 0; --i) bits_.push_back(((value >> i) & 1) != 0);
    }
    std::size_t size() const { return bits_.size(); }
    std::vector<uint8_t> bytes() const {
        std::vector<uint8_t> out(bits_.size() / 8, 0);
        for (std::size_t i = 0; i < out.size() * 8; ++i) {
            if (bits_[i]) out[i / 8] = static_cast<uint8_t>(out[i / 8] | (0x80 >> (i % 8)));
        }
        return out;
    }

private:
    std::vector<bool> bits_;
};

// Byte mode, terminator, padding to the version's data capacity.
std::vector<uint8_t> data_for(const std::string& text, int version) {
    const std::size_t capacity = static_cast<std::size_t>(data_codewords(version)) * 8;
    Bits b;
    b.put(0x4, 4);
    b.put(static_cast<uint32_t>(text.size()), version < 10 ? 8 : 16);
    for (char c : text) b.put(static_cast<uint8_t>(c), 8);
    b.put(0, static_cast<int>(std::min<std::size_t>(4, capacity - b.size())));
    b.put(0, static_cast<int>((8 - b.size() % 8) % 8));
    for (uint32_t pad = 0xEC; b.size() < capacity; pad ^= 0xEC ^ 0x11) b.put(pad, 8);
    return b.bytes();
}

// Split into blocks, append each block's error correction, interleave.
std::vector<uint8_t> codewords_for(const std::vector<uint8_t>& data, int version) {
    const Blocks& spec = kLevelM[version];
    std::vector<std::vector<uint8_t>> blocks;
    std::vector<std::vector<uint8_t>> eccs;
    std::size_t at = 0;
    for (int g = 0; g < 2; ++g) {
        const int count = g == 0 ? spec.g1_blocks : spec.g2_blocks;
        const int length = g == 0 ? spec.g1_data : spec.g2_data;
        for (int i = 0; i < count; ++i) {
            blocks.emplace_back(data.begin() + static_cast<long>(at), data.begin() + static_cast<long>(at + length));
            at += static_cast<std::size_t>(length);
            eccs.push_back(qr_reed_solomon(blocks.back(), spec.ecc));
        }
    }
    std::vector<uint8_t> out;
    const std::size_t longest = static_cast<std::size_t>(std::max(spec.g1_data, spec.g2_data));
    for (std::size_t i = 0; i < longest; ++i) {
        for (const auto& b : blocks) {
            if (i < b.size()) out.push_back(b[i]);
        }
    }
    for (std::size_t i = 0; i < static_cast<std::size_t>(spec.ecc); ++i) {
        for (const auto& e : eccs) out.push_back(e[i]);
    }
    return out;
}

class Matrix {
public:
    explicit Matrix(int version)
        : version_(version), size_(17 + 4 * version),
          dark_(static_cast<std::size_t>(size_ * size_), false),
          function_(static_cast<std::size_t>(size_ * size_), false) {
        draw_function_patterns();
    }

    void place(const std::vector<uint8_t>& codewords) {
        std::size_t i = 0;
        const std::size_t total = codewords.size() * 8;
        for (int right = size_ - 1; right >= 1; right -= 2) {
            if (right == 6) right = 5;   // the vertical timing column
            for (int vert = 0; vert < size_; ++vert) {
                for (int j = 0; j < 2; ++j) {
                    const int x = right - j;
                    const bool upward = ((right + 1) & 2) == 0;
                    const int y = upward ? size_ - 1 - vert : vert;
                    if (function_[idx(x, y)] || i >= total) continue;
                    dark_[idx(x, y)] = ((codewords[i >> 3] >> (7 - (i & 7))) & 1) != 0;
                    ++i;
                }
            }
        }
    }

    void apply_mask(int mask) {
        for (int y = 0; y < size_; ++y) {
            for (int x = 0; x < size_; ++x) {
                if (!function_[idx(x, y)] && masked(mask, x, y)) dark_[idx(x, y)] = !dark_[idx(x, y)];
            }
        }
    }

    void draw_format(int mask) {
        const uint32_t bits = qr_format_bits_m(mask);
        const auto bit = [bits](int i) { return ((bits >> i) & 1) != 0; };
        for (int i = 0; i <= 5; ++i) set_function(8, i, bit(i));
        set_function(8, 7, bit(6));
        set_function(8, 8, bit(7));
        set_function(7, 8, bit(8));
        for (int i = 9; i < 15; ++i) set_function(14 - i, 8, bit(i));
        for (int i = 0; i < 8; ++i) set_function(size_ - 1 - i, 8, bit(i));
        for (int i = 8; i < 15; ++i) set_function(8, size_ - 15 + i, bit(i));
        set_function(8, size_ - 8, true);   // the dark module
    }

    long penalty() const;

    int size() const { return size_; }
    const std::vector<bool>& dark() const { return dark_; }

private:
    std::size_t idx(int x, int y) const { return static_cast<std::size_t>(y * size_ + x); }
    bool get(int x, int y) const { return dark_[idx(x, y)]; }
    void set_function(int x, int y, bool dark) {
        dark_[idx(x, y)] = dark;
        function_[idx(x, y)] = true;
    }

    static bool masked(int mask, int x, int y) {
        switch (mask) {
            case 0: return (x + y) % 2 == 0;
            case 1: return y % 2 == 0;
            case 2: return x % 3 == 0;
            case 3: return (x + y) % 3 == 0;
            case 4: return (x / 3 + y / 2) % 2 == 0;
            case 5: return x * y % 2 + x * y % 3 == 0;
            case 6: return (x * y % 2 + x * y % 3) % 2 == 0;
            default: return ((x + y) % 2 + x * y % 3) % 2 == 0;
        }
    }

    void draw_finder(int cx, int cy) {
        for (int dy = -4; dy <= 4; ++dy) {
            for (int dx = -4; dx <= 4; ++dx) {
                const int x = cx + dx;
                const int y = cy + dy;
                if (x < 0 || y < 0 || x >= size_ || y >= size_) continue;
                const int d = std::max(std::abs(dx), std::abs(dy));
                set_function(x, y, d != 2 && d != 4);
            }
        }
    }

    void draw_alignment(int cx, int cy) {
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) set_function(cx + dx, cy + dy, std::max(std::abs(dx), std::abs(dy)) != 1);
        }
    }

    void draw_version() {
        if (version_ < 7) return;
        const uint32_t bits = qr_version_bits(version_);
        for (int i = 0; i < 18; ++i) {
            const bool b = ((bits >> i) & 1) != 0;
            const int a = size_ - 11 + i % 3;
            const int c = i / 3;
            set_function(a, c, b);
            set_function(c, a, b);
        }
    }

    void draw_function_patterns() {
        for (int i = 0; i < size_; ++i) {
            set_function(6, i, i % 2 == 0);
            set_function(i, 6, i % 2 == 0);
        }
        draw_finder(3, 3);
        draw_finder(size_ - 4, 3);
        draw_finder(3, size_ - 4);
        const std::vector<int>& at = kAlignment[version_];
        const std::size_t n = at.size();
        for (std::size_t i = 0; i < n; ++i) {
            for (std::size_t j = 0; j < n; ++j) {
                const bool on_finder = (i == 0 && j == 0) || (i == 0 && j == n - 1) || (i == n - 1 && j == 0);
                if (!on_finder) draw_alignment(at[i], at[j]);
            }
        }
        draw_format(0);   // reserves the area; drawn for real once the mask is chosen
        draw_version();
    }

    int version_;
    int size_;
    std::vector<bool> dark_;
    std::vector<bool> function_;
};

// ISO/IEC 18004 section 7.8.3: runs, 2x2 blocks, finder look-alikes, and
// the balance of dark and light.
long Matrix::penalty() const {
    long score = 0;
    const auto line = [this](bool rows, int a, int b) { return rows ? get(b, a) : get(a, b); };
    for (int pass = 0; pass < 2; ++pass) {
        const bool rows = pass == 0;
        for (int a = 0; a < size_; ++a) {
            int run = 1;
            for (int b = 1; b <= size_; ++b) {
                if (b < size_ && line(rows, a, b) == line(rows, a, b - 1)) {
                    ++run;
                    continue;
                }
                if (run >= 5) score += 3 + (run - 5);
                run = 1;
            }
            for (int b = 0; b + 11 <= size_; ++b) {
                static const bool kA[11] = {true, false, true, true, true, false, true, false, false, false, false};
                static const bool kB[11] = {false, false, false, false, true, false, true, true, true, false, true};
                bool match_a = true;
                bool match_b = true;
                for (int k = 0; k < 11; ++k) {
                    match_a = match_a && line(rows, a, b + k) == kA[k];
                    match_b = match_b && line(rows, a, b + k) == kB[k];
                }
                if (match_a) score += 40;
                if (match_b) score += 40;
            }
        }
    }
    long dark = 0;
    for (int y = 0; y < size_; ++y) {
        for (int x = 0; x < size_; ++x) {
            if (get(x, y)) ++dark;
            if (x + 1 < size_ && y + 1 < size_ && get(x, y) == get(x + 1, y) && get(x, y) == get(x, y + 1) &&
                get(x, y) == get(x + 1, y + 1)) {
                score += 3;
            }
        }
    }
    const long total = static_cast<long>(size_) * size_;
    const long k = (std::labs(dark * 20 - total * 10) + total - 1) / total - 1;
    score += k * 10;
    return score;
}

}  // namespace

std::vector<uint8_t> qr_reed_solomon(const std::vector<uint8_t>& data, int degree) {
    const std::vector<uint8_t> divisor = rs_divisor(degree);
    std::vector<uint8_t> rem(divisor.size(), 0);
    for (uint8_t b : data) {
        const uint8_t factor = static_cast<uint8_t>(b ^ rem.front());
        rem.erase(rem.begin());
        rem.push_back(0);
        for (std::size_t i = 0; i < rem.size(); ++i) rem[i] ^= gf_multiply(divisor[i], factor);
    }
    return rem;
}

uint32_t qr_format_bits_m(int mask) {
    const uint32_t data = static_cast<uint32_t>(mask & 7);   // level M is 00
    uint32_t rem = data;
    for (int i = 0; i < 10; ++i) rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    return ((data << 10) | (rem & 0x3ff)) ^ 0x5412;
}

uint32_t qr_version_bits(int version) {
    uint32_t rem = static_cast<uint32_t>(version);
    for (int i = 0; i < 12; ++i) rem = (rem << 1) ^ ((rem >> 11) * 0x1F25);
    return (static_cast<uint32_t>(version) << 12) | (rem & 0xfff);
}

bool qr_encode(const std::string& text, QrCode& out) {
    int version = 1;
    for (; version <= kMaxVersion; ++version) {
        const std::size_t need = 4 + (version < 10 ? 8 : 16) + 8 * text.size();
        if (need <= static_cast<std::size_t>(data_codewords(version)) * 8) break;
    }
    if (version > kMaxVersion) return false;
    Matrix m(version);
    m.place(codewords_for(data_for(text, version), version));
    int best = 0;
    long best_score = LONG_MAX;
    for (int mask = 0; mask < 8; ++mask) {
        m.apply_mask(mask);
        m.draw_format(mask);
        const long score = m.penalty();
        if (score < best_score) {
            best = mask;
            best_score = score;
        }
        m.apply_mask(mask);   // XOR again: undone
    }
    m.apply_mask(best);
    m.draw_format(best);
    out.version = version;
    out.size = m.size();
    out.mask = best;
    out.dark = m.dark();
    return true;
}

}  // namespace sonora::ui
