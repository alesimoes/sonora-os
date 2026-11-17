// SPDX-License-Identifier: GPL-3.0-or-later
// Synthetic MXF OP-Atom files built here; no real Avid file is committed.
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "mxf_essence.h"
#include "sonora/wav_reader.h"

using namespace sonora;
namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

static int g_fail = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++g_fail; } } while (0)

static void put(Bytes& b, uint64_t v, int n) {
    for (int i = n - 1; i >= 0; --i) b.push_back(static_cast<uint8_t>(v >> (8 * i)));
}
static void prop(Bytes& b, unsigned tag, const Bytes& v) {
    put(b, tag, 2);
    put(b, v.size(), 2);
    b.insert(b.end(), v.begin(), v.end());
}
static Bytes u32(uint32_t v) { Bytes b; put(b, v, 4); return b; }

static void klv(Bytes& f, const Bytes& key, const Bytes& v, bool lie_about_length = false) {
    f.insert(f.end(), key.begin(), key.end());
    f.push_back(0x84);  // 4-byte BER length
    put(f, v.size() + (lie_about_length ? 1000 : 0), 4);
    f.insert(f.end(), v.begin(), v.end());
}

static Bytes desc_key() {
    return {0x06, 0x0E, 0x2B, 0x34, 0x02, 0x53, 0x01, 0x01, 0x0D, 0x01, 0x01, 0x01, 0x01, 0x01, 0x42, 0x00};
}
static Bytes essence_key(uint8_t first = 0x06) {
    return {first, 0x0E, 0x2B, 0x34, 0x01, 0x02, 0x01, 0x01, 0x0D, 0x01, 0x03, 0x01, 0x16, 0x01, 0x01, 0x00};
}

static Bytes descriptor(uint32_t ch, uint32_t bits, uint32_t rate) {
    Bytes d, coding = {0x06, 0x0E, 0x2B, 0x34, 0x04, 0x01, 0x01, 0x01, 0x04, 0x02, 0x02, 0x01, 0x01, 0, 0, 0};
    Bytes r;
    put(r, rate, 4);
    put(r, 1, 4);
    prop(d, 0x3D03, r);
    prop(d, 0x3D07, u32(ch));
    prop(d, 0x3D01, u32(bits));
    prop(d, 0x3D06, coding);
    return d;
}

static Bytes pcm(const std::vector<int32_t>& s, uint32_t bits) {
    Bytes b;
    for (int32_t v : s)
        for (uint32_t i = 0; i < bits / 8; ++i) b.push_back(static_cast<uint8_t>(static_cast<uint32_t>(v) >> (8 * i)));
    return b;
}

static void save(const fs::path& p, const Bytes& b) {
    std::FILE* f = std::fopen(p.string().c_str(), "wb");
    std::fwrite(b.data(), 1, b.size(), f);
    std::fclose(f);
}

static Bytes build(uint32_t ch, uint32_t bits, const std::vector<int32_t>& s) {
    Bytes f;
    klv(f, {0x06, 0x0E, 0x2B, 0x34, 0x02, 0x05, 0x01, 0x01, 0x0D, 0x01, 0x02, 0x01, 0x01, 0x02, 0x04, 0x00}, Bytes(16, 0));
    klv(f, desc_key(), descriptor(ch, bits, 48000));
    klv(f, essence_key(), pcm(s, bits));
    return f;
}

static void round_trip(const fs::path& dir, uint32_t ch, uint32_t bits) {
    std::vector<int32_t> s;
    const int frames = 5000;  // spans more than one 4096-frame chunk
    const int32_t top = (1 << (bits - 1)) - 1;
    for (int i = 0; i < frames * static_cast<int>(ch); ++i) s.push_back((i * 7919 % (2 * top)) - top);
    s[0] = -top - 1;
    const fs::path in = dir / "in.mxf", out = dir / "out.wav";
    fs::remove(out);
    save(in, build(ch, bits, s));
    std::string err;
    CHECK(interchange::mxf_to_wav(in.string(), out.string(), err));
    WavReader r;
    CHECK(r.open(out.string(), err));
    CHECK(r.channels() == ch && r.sample_rate() == 48000 && r.frames() == frames);
    std::vector<float> got(static_cast<size_t>(frames) * ch);
    CHECK(r.read(0, frames, got.data()) == frames);
    const float scale = static_cast<float>(1u << (bits - 1));
    bool same = true;
    for (size_t i = 0; i < s.size(); ++i) same = same && got[i] == static_cast<float>(s[i]) / scale;
    CHECK(same);
}

static void fails(const fs::path& dir, const char* what, const Bytes& data, const char* needle) {
    const fs::path in = dir / "bad.mxf", out = dir / "bad.wav";
    fs::remove(out);
    save(in, data);
    std::string err;
    const bool ok = interchange::mxf_to_wav(in.string(), out.string(), err);
    if (ok || err.find(needle) == std::string::npos || fs::exists(out)) {
        std::printf("FAIL %s: ok=%d err='%s' wav=%d\n", what, ok, err.c_str(), fs::exists(out));
        ++g_fail;
    }
}

int main() {
    const fs::path dir = fs::temp_directory_path() / "sonora_mxf_test";
    fs::remove_all(dir);
    fs::create_directories(dir);

    round_trip(dir, 1, 16);
    round_trip(dir, 2, 16);
    round_trip(dir, 1, 24);
    round_trip(dir, 2, 24);

    const std::vector<int32_t> s = {1, 2, 3, 4};
    Bytes good = build(2, 24, s);
    fails(dir, "truncated", Bytes(good.begin(), good.end() - 5), "past the end");
    fails(dir, "short header", Bytes(good.begin(), good.begin() + 10), "truncated");
    {
        Bytes f;
        klv(f, desc_key(), descriptor(2, 24, 48000));
        klv(f, essence_key(0x07), pcm(s, 24));  // wrong key: not a sound element
        fails(dir, "wrong key", f, "no sound essence");
    }
    {
        Bytes f;
        klv(f, desc_key(), descriptor(0, 24, 48000));
        klv(f, essence_key(), pcm(s, 24));
        fails(dir, "zero channels", f, "channel count");
    }
    {
        Bytes f;
        klv(f, desc_key(), descriptor(2, 24, 48000));
        klv(f, essence_key(), pcm(s, 24), true);
        fails(dir, "length past EOF", f, "past the end");
    }
    {
        // 8-byte BER length 2^32 + 12: truncated to 32 bits it would be 12, which
        // matches the 12 bytes present. The 64-bit length and offset must reject it.
        Bytes f;
        klv(f, desc_key(), descriptor(2, 24, 48000));
        const Bytes k = essence_key();
        f.insert(f.end(), k.begin(), k.end());
        f.push_back(0x88);
        put(f, (1ull << 32) + 12, 8);
        const Bytes p = pcm(s, 24);
        f.insert(f.end(), p.begin(), p.end());
        fails(dir, "length past 4 GiB", f, "past the end");
    }
    {
        Bytes f;
        klv(f, desc_key(), descriptor(2, 12, 48000));
        klv(f, essence_key(), pcm(s, 24));
        fails(dir, "12 bit", f, "12-bit");
    }
    {
        Bytes f;
        klv(f, essence_key(), pcm(s, 24));
        fails(dir, "no descriptor", f, "before any sound descriptor");
    }
    {
        Bytes f;
        Bytes d = descriptor(2, 24, 48000);
        d[d.size() - 8 - 0] = 0x7F;  // byte 8 of the UL: not the PCM family
        klv(f, desc_key(), d);
        klv(f, essence_key(), pcm(s, 24));
        fails(dir, "compressed", f, "compressed");
    }
    std::string err;
    CHECK(!interchange::mxf_to_wav((dir / "none.mxf").string(), (dir / "n.wav").string(), err));

    fs::remove_all(dir);
    if (g_fail == 0) std::printf("mxf_essence: ok\n");
    return g_fail ? 1 : 0;
}
