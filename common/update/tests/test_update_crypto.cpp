// SPDX-License-Identifier: GPL-3.0-or-later
//
// The hand-written crypto against published answers: FIPS 180-4 digests,
// RFC 8032 section 7.1 signatures, and the refusals a verifier must make
// (one bit changed, another key, a short or non-canonical signature).
#include <string>

#include "golden_vectors.h"
#include "sonora/update/ed25519.h"
#include "sonora/update/sha2.h"
#include "test_check.h"

using namespace sonora::update;

namespace {

std::string sha512_hex(const std::string& s) {
    Sha512 h;
    h.update(s.data(), s.size());
    const auto d = h.finish();
    return to_hex(d.data(), d.size());
}

void digests() {
    CHECK(sha256_hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(sha256_hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(sha256_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(sha256_hex(std::string(1000, 'a')) ==
          "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3");
    CHECK(sha512_hex("abc") ==
          "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a"
          "2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f");
    CHECK(sha512_hex(std::string(1000, 'a')) ==
          "67ba5535a46e3f86dbfbed8cbbaf0125c76ed549ff8b0b9e03e0c88cf90fa634"
          "fa7b12b47d77b694de488ace8d9a65967dc96df599727d3292a8d9d447709c97");
    // Fed in uneven pieces, the same digest.
    Sha256 h;
    const std::string a(1000, 'a');
    h.update(a.data(), 3);
    h.update(a.data() + 3, 61);
    h.update(a.data() + 64, 936);
    const auto d = h.finish();
    CHECK(to_hex(d.data(), d.size()) == sha256_hex(a));
}

void rfc8032() {
    CHECK(ed25519_verify(key_of(golden::kRfc1Key), unhex(golden::kRfc1Msg), unhex(golden::kRfc1Sig)));
    CHECK(ed25519_verify(key_of(golden::kRfc2Key), unhex(golden::kRfc2Msg), unhex(golden::kRfc2Sig)));
    CHECK(ed25519_verify(key_of(golden::kRfc3Key), unhex(golden::kRfc3Msg), unhex(golden::kRfc3Sig)));
    // Another vector's message or key.
    CHECK(!ed25519_verify(key_of(golden::kRfc1Key), unhex(golden::kRfc2Msg), unhex(golden::kRfc1Sig)));
    CHECK(!ed25519_verify(key_of(golden::kRfc2Key), unhex(golden::kRfc2Msg), unhex(golden::kRfc1Sig)));
}

void refusals() {
    const PublicKey key = key_of(golden::kCurrentKey);
    const std::string good = golden::kGood;
    const std::string sig = unhex(golden::kGoodSig);
    CHECK(ed25519_verify(key, good, sig));
    for (std::size_t byte : {std::size_t{0}, std::size_t{31}, std::size_t{32}, std::size_t{63}}) {
        std::string bent = sig;
        bent[byte] = static_cast<char>(bent[byte] ^ 1);
        CHECK(!ed25519_verify(key, good, bent));
    }
    std::string bent_message = good;
    bent_message[10] = static_cast<char>(bent_message[10] ^ 1);
    CHECK(!ed25519_verify(key, bent_message, sig));
    CHECK(!ed25519_verify(key, good.substr(0, good.size() - 1), sig));
    CHECK(!ed25519_verify(key, good, sig.substr(0, 63)));
    CHECK(!ed25519_verify(key, good, std::string{}));
    CHECK(!ed25519_verify(key_of(golden::kStrangerKey), good, sig));
    // S + L verifies on a lax verifier; it must not here (one signature, one form).
    std::string malleable = sig;
    static const uint8_t kL[32] = {0xed, 0xd3, 0xf5, 0x5c, 0x1a, 0x63, 0x12, 0x58, 0xd6, 0x9c, 0xf7,
                                   0xa2, 0xde, 0xf9, 0xde, 0x14, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                   0, 0, 0, 0, 0x10};
    int carry = 0;
    for (int i = 0; i < 32; ++i) {
        const int v = static_cast<uint8_t>(malleable[32 + i]) + kL[i] + carry;
        malleable[32 + i] = static_cast<char>(v & 0xff);
        carry = v >> 8;
    }
    CHECK(!ed25519_verify(key, good, malleable));
}

void key_lists() {
    const std::string both = std::string(golden::kCurrentKey) + ", " + golden::kNextKey;
    const auto keys = parse_public_keys(both);
    CHECK(keys.size() == 2);
    CHECK(parse_public_keys("").empty());
    CHECK(parse_public_keys("zz").empty());
    CHECK(parse_public_keys(both + "," + golden::kStrangerKey).size() == 2);
    const Ed25519Verifier rotating(keys);
    CHECK(rotating.verify(golden::kGood, unhex(golden::kGoodSig)));
    CHECK(rotating.verify(golden::kGood, unhex(golden::kGoodSigNext)));
    CHECK(!rotating.verify(golden::kGood, unhex(golden::kGoodSigStranger)));
    const Ed25519Verifier none({});
    CHECK(none.empty());
    CHECK(!none.verify(golden::kGood, unhex(golden::kGoodSig)));
}

}  // namespace

int main() {
    digests();
    rfc8032();
    refusals();
    key_lists();
    return finish("test_update_crypto");
}
