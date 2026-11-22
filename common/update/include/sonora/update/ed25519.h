// SPDX-License-Identifier: GPL-3.0-or-later
//
// Ed25519 verification (RFC 8032), the SignatureVerifier behind the update
// check (ADR-0344 section 3). Verify only: the app never signs; the owner
// signs offline with tools/sign-manifest.sh.
//
// Library choice (ADR-0344 open question 1): neither libsodium (not in the
// build image, one more runtime package on .deb, image and Windows) nor a
// vendored tree. The field and group arithmetic follow TweetNaCl (public
// domain, Bernstein, van Gastel, Janssen, Lange, Schwabe, Smetsers), which
// is about 200 lines; its notice is in THIRD-PARTY-NOTICES.
//
// Neutral (ADR-0008). Never on the audio thread.
#pragma once

#include <string_view>
#include <vector>

#include "sonora/update/verify.h"

namespace sonora::update {

// True only for a valid signature of `message` by `key`. Non-canonical S
// (not below the group order) is refused, so a signature has one form.
bool ed25519_verify(const PublicKey& key, std::string_view message, std::string_view signature);

// The built-in keys: the current one and, during a rotation, the next. A
// release made with the next key is accepted by an app that ships both;
// the app after it drops the old one (docs/update-publishing.md).
class Ed25519Verifier final : public SignatureVerifier {
public:
    explicit Ed25519Verifier(std::vector<PublicKey> keys);
    bool verify(std::string_view message, std::string_view signature) const override;
    bool empty() const { return keys_.empty(); }

private:
    std::vector<PublicKey> keys_;
};

// "hex,hex" (the build's SONORA_UPDATE_PUBLIC_KEYS) into keys; at most two,
// a malformed entry is dropped.
std::vector<PublicKey> parse_public_keys(std::string_view list);

}  // namespace sonora::update
