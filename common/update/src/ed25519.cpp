// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ed25519 verify after TweetNaCl's crypto_sign_open (public domain): field
// elements as sixteen 16-bit limbs in int64, extended coordinates. The
// constants were computed (d, 2d, the base point, sqrt(-1), L), not typed.
// Nothing here is secret, so only the final comparison needs constant time.
#include "sonora/update/ed25519.h"

#include <cstdint>
#include <cstring>

#include "sonora/update/sha2.h"

namespace sonora::update {

namespace {

using gf = int64_t[16];

const gf kGf0 = {0};
const gf kGf1 = {1};
const gf kD = {0x78a3, 0x1359, 0x4dca, 0x75eb, 0xd8ab, 0x4141, 0x0a4d, 0x0070,
               0xe898, 0x7779, 0x4079, 0x8cc7, 0xfe73, 0x2b6f, 0x6cee, 0x5203};
const gf kD2 = {0xf159, 0x26b2, 0x9b94, 0xebd6, 0xb156, 0x8283, 0x149a, 0x00e0,
                0xd130, 0xeef3, 0x80f2, 0x198e, 0xfce7, 0x56df, 0xd9dc, 0x2406};
const gf kX = {0xd51a, 0x8f25, 0x2d60, 0xc956, 0xa7b2, 0x9525, 0xc760, 0x692c,
               0xdc5c, 0xfdd6, 0xe231, 0xc0a4, 0x53fe, 0xcd6e, 0x36d3, 0x2169};
const gf kY = {0x6658, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666,
               0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666};
const gf kI = {0xa0b0, 0x4a0e, 0x1b27, 0xc4ee, 0xe478, 0xad2f, 0x1806, 0x2f43,
               0xd7a7, 0x3dfb, 0x0099, 0x2b4d, 0xdf0b, 0x4fc1, 0x2480, 0x2b83};
const uint8_t kL[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7,
                        0xa2, 0xde, 0xf9, 0xde, 0x14, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                        0, 0, 0, 0, 0x10};

bool equal_32(const uint8_t* a, const uint8_t* b) {
    uint8_t diff = 0;
    for (int i = 0; i < 32; ++i) diff = static_cast<uint8_t>(diff | (a[i] ^ b[i]));
    return diff == 0;
}

void set(gf r, const gf a) { std::memcpy(r, a, sizeof(gf)); }

// Multiplications instead of TweetNaCl's left shifts: a negative left shift
// is undefined in C++17.
void carry(gf o) {
    for (int i = 0; i < 16; ++i) {
        o[i] += int64_t{1} << 16;
        const int64_t c = o[i] >> 16;
        o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
        o[i] -= c * 65536;
    }
}

void select(gf p, gf q, int64_t b) {
    const int64_t c = ~(b - 1);
    for (int i = 0; i < 16; ++i) {
        const int64_t t = c & (p[i] ^ q[i]);
        p[i] ^= t;
        q[i] ^= t;
    }
}

void pack_field(uint8_t* o, const gf n) {
    gf m, t;
    set(t, n);
    carry(t);
    carry(t);
    carry(t);
    for (int j = 0; j < 2; ++j) {
        m[0] = t[0] - 0xffed;
        for (int i = 1; i < 15; ++i) {
            m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1);
            m[i - 1] &= 0xffff;
        }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        const int64_t b = (m[15] >> 16) & 1;
        m[14] &= 0xffff;
        select(t, m, 1 - b);
    }
    for (int i = 0; i < 16; ++i) {
        o[2 * i] = static_cast<uint8_t>(t[i] & 0xff);
        o[2 * i + 1] = static_cast<uint8_t>(t[i] >> 8);
    }
}

bool field_differs(const gf a, const gf b) {
    uint8_t c[32], d[32];
    pack_field(c, a);
    pack_field(d, b);
    return !equal_32(c, d);
}

uint8_t parity(const gf a) {
    uint8_t d[32];
    pack_field(d, a);
    return d[0] & 1;
}

void unpack_field(gf o, const uint8_t* n) {
    for (int i = 0; i < 16; ++i) o[i] = n[2 * i] + (int64_t{n[2 * i + 1]} << 8);
    o[15] &= 0x7fff;
}

void add_f(gf o, const gf a, const gf b) {
    for (int i = 0; i < 16; ++i) o[i] = a[i] + b[i];
}
void sub_f(gf o, const gf a, const gf b) {
    for (int i = 0; i < 16; ++i) o[i] = a[i] - b[i];
}
void mul_f(gf o, const gf a, const gf b) {
    int64_t t[31] = {0};
    for (int i = 0; i < 16; ++i)
        for (int j = 0; j < 16; ++j) t[i + j] += a[i] * b[j];
    for (int i = 0; i < 15; ++i) t[i] += 38 * t[i + 16];
    for (int i = 0; i < 16; ++i) o[i] = t[i];
    carry(o);
    carry(o);
}
void square_f(gf o, const gf a) { mul_f(o, a, a); }

void invert(gf o, const gf i) {
    gf c;
    set(c, i);
    for (int a = 253; a >= 0; --a) {
        square_f(c, c);
        if (a != 2 && a != 4) mul_f(c, c, i);
    }
    set(o, c);
}

void pow2523(gf o, const gf i) {
    gf c;
    set(c, i);
    for (int a = 250; a >= 0; --a) {
        square_f(c, c);
        if (a != 1) mul_f(c, c, i);
    }
    set(o, c);
}

using point = gf[4];

// p += q; q may be p.
void point_add(point p, point q) {
    gf a, b, c, d, t, e, f, g, h;
    sub_f(a, p[1], p[0]);
    sub_f(t, q[1], q[0]);
    mul_f(a, a, t);
    add_f(b, p[0], p[1]);
    add_f(t, q[0], q[1]);
    mul_f(b, b, t);
    mul_f(c, p[3], q[3]);
    mul_f(c, c, kD2);
    mul_f(d, p[2], q[2]);
    add_f(d, d, d);
    sub_f(e, b, a);
    sub_f(f, d, c);
    add_f(g, d, c);
    add_f(h, b, a);
    mul_f(p[0], e, f);
    mul_f(p[1], h, g);
    mul_f(p[2], g, f);
    mul_f(p[3], e, h);
}

void point_swap(point p, point q, int64_t b) {
    for (int i = 0; i < 4; ++i) select(p[i], q[i], b);
}

void point_pack(uint8_t* r, point p) {
    gf tx, ty, zi;
    invert(zi, p[2]);
    mul_f(tx, p[0], zi);
    mul_f(ty, p[1], zi);
    pack_field(r, ty);
    r[31] ^= static_cast<uint8_t>(parity(tx) << 7);
}

void scalar_mult(point p, point q, const uint8_t* s) {
    set(p[0], kGf0);
    set(p[1], kGf1);
    set(p[2], kGf1);
    set(p[3], kGf0);
    for (int i = 255; i >= 0; --i) {
        const int64_t b = (s[i / 8] >> (i & 7)) & 1;
        point_swap(p, q, b);
        point_add(q, p);
        point_add(p, p);
        point_swap(p, q, b);
    }
}

void scalar_base(point p, const uint8_t* s) {
    point q;
    set(q[0], kX);
    set(q[1], kY);
    set(q[2], kGf1);
    mul_f(q[3], kX, kY);
    scalar_mult(p, q, s);
}

void mod_l(uint8_t* r, int64_t x[64]) {
    for (int i = 63; i >= 32; --i) {
        int64_t c = 0;
        int j = i - 32;
        for (; j < i - 12; ++j) {
            x[j] += c - 16 * x[i] * kL[j - (i - 32)];
            c = (x[j] + 128) >> 8;
            x[j] -= c * 256;
        }
        x[j] += c;
        x[i] = 0;
    }
    int64_t c = 0;
    for (int j = 0; j < 32; ++j) {
        x[j] += c - (x[31] >> 4) * kL[j];
        c = x[j] >> 8;
        x[j] &= 255;
    }
    for (int j = 0; j < 32; ++j) x[j] -= c * kL[j];
    for (int i = 0; i < 32; ++i) {
        x[i + 1] += x[i] >> 8;
        r[i] = static_cast<uint8_t>(x[i] & 255);
    }
}

void reduce(uint8_t* r) {
    int64_t x[64];
    for (int i = 0; i < 64; ++i) x[i] = r[i];
    for (int i = 0; i < 64; ++i) r[i] = 0;
    mod_l(r, x);
}

// -A from its encoding; false when it is not a point.
bool unpack_negated(point r, const uint8_t* p) {
    gf t, chk, num, den, den2, den4, den6;
    set(r[2], kGf1);
    unpack_field(r[1], p);
    square_f(num, r[1]);
    mul_f(den, num, kD);
    sub_f(num, num, r[2]);
    add_f(den, r[2], den);
    square_f(den2, den);
    square_f(den4, den2);
    mul_f(den6, den4, den2);
    mul_f(t, den6, num);
    mul_f(t, t, den);
    pow2523(t, t);
    mul_f(t, t, num);
    mul_f(t, t, den);
    mul_f(t, t, den);
    mul_f(r[0], t, den);
    square_f(chk, r[0]);
    mul_f(chk, chk, den);
    if (field_differs(chk, num)) mul_f(r[0], r[0], kI);
    square_f(chk, r[0]);
    mul_f(chk, chk, den);
    if (field_differs(chk, num)) return false;
    if (parity(r[0]) == (p[31] >> 7)) sub_f(r[0], kGf0, r[0]);
    mul_f(r[3], r[0], r[1]);
    return true;
}

// S below the group order L, compared from the top byte down.
bool scalar_canonical(const uint8_t* s) {
    for (int i = 31; i >= 0; --i) {
        if (s[i] < kL[i]) return true;
        if (s[i] > kL[i]) return false;
    }
    return false;
}

}  // namespace

bool ed25519_verify(const PublicKey& key, std::string_view message, std::string_view signature) {
    if (signature.size() != kSignatureBytes) return false;
    const auto* sig = reinterpret_cast<const uint8_t*>(signature.data());
    if (!scalar_canonical(sig + 32)) return false;
    point p, q;
    if (!unpack_negated(q, key.data())) return false;

    Sha512 hash;
    hash.update(sig, 32);
    hash.update(key.data(), key.size());
    hash.update(message.data(), message.size());
    std::array<uint8_t, 64> h = hash.finish();
    reduce(h.data());

    // [h](-A) + [S]B must be R.
    scalar_mult(p, q, h.data());
    scalar_base(q, sig + 32);
    point_add(p, q);
    uint8_t t[32];
    point_pack(t, p);
    return equal_32(sig, t);
}

Ed25519Verifier::Ed25519Verifier(std::vector<PublicKey> keys) : keys_(std::move(keys)) {}

bool Ed25519Verifier::verify(std::string_view message, std::string_view signature) const {
    // Every key is tried, so the time does not say which one signed.
    bool ok = false;
    for (const PublicKey& k : keys_) ok = ed25519_verify(k, message, signature) || ok;
    return ok;
}

std::vector<PublicKey> parse_public_keys(std::string_view list) {
    std::vector<PublicKey> keys;
    while (!list.empty() && keys.size() < 2) {
        const std::size_t comma = list.find(',');
        std::string_view item = list.substr(0, comma);
        list = comma == std::string_view::npos ? std::string_view{} : list.substr(comma + 1);
        while (!item.empty() && item.front() == ' ') item.remove_prefix(1);
        while (!item.empty() && item.back() == ' ') item.remove_suffix(1);
        std::string bytes;
        if (item.size() != 2 * kPublicKeyBytes || !from_hex(item, bytes)) continue;
        PublicKey k{};
        std::memcpy(k.data(), bytes.data(), k.size());
        keys.push_back(k);
    }
    return keys;
}

}  // namespace sonora::update
