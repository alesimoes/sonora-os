#!/usr/bin/env bash
# The owner's update tools end to end with a throwaway key (ADR-0344): the
# key is made outside any repository and refused inside one, the manifest
# pins the package's size and digest, the signature verifies and stops
# verifying when one byte changes, a wrong --expect-pub refuses to sign.
# Needs the openssl command-line tool; no network.
set -euo pipefail

here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }

"$here/update-keygen.sh" "$work/keys" >"$work/pub.txt"
pub=$(tr -d '\n' <"$work/pub.txt")
[[ $pub =~ ^[0-9a-f]{64}$ ]] || fail "public key is not 64 hex digits: $pub"
[[ $(stat -c %a "$work/keys/sonora-update.key") == 600 ]] || fail "key is not mode 600"
if "$here/update-keygen.sh" "$work/keys" >/dev/null 2>&1; then fail "overwrote a key"; fi
if "$here/update-keygen.sh" "$here/../build-update-keygen-test" >/dev/null 2>&1; then
    rm -rf "$here/../build-update-keygen-test"
    fail "made a key inside the repository"
fi
rm -rf "$here/../build-update-keygen-test"

printf 'not really a package\n' >"$work/sonora_1.3.0_amd64.deb"
"$here/publish-update-manifest.sh" --out "$work/site" --version 1.3.0 \
    --deb "$work/sonora_1.3.0_amd64.deb" --deb-url https://u.example/sonora_1.3.0_amd64.deb \
    --notes-url https://u.example/notes/1.3.0 --min-supported 1.0.0 --revoked 1.2.1 \
    --issued 2026-11-22 --days 92 --key "$work/keys/sonora-update.key" --expect-pub "$pub" >/dev/null
m="$work/site/stable/manifest.json"
sha=$(sha256sum "$work/sonora_1.3.0_amd64.deb" | cut -d' ' -f1)
grep -q "\"sha256\":\"$sha\",\"size\":21}" "$m" || fail "manifest does not pin the package: $(cat "$m")"
grep -q '"expires":"2027-02-22"' "$m" || fail "expiry not issued + 92 days"
grep -q '"revoked":\["1.2.1"\]' "$m" || fail "revoked list missing"
[[ $(wc -c <"$m.sig") -eq 64 ]] || fail "signature is not 64 raw bytes"

pem="$work/pub.pem"
openssl pkey -in "$work/keys/sonora-update.key" -pubout -out "$pem"
openssl pkeyutl -verify -rawin -pubin -inkey "$pem" -in "$m" -sigfile "$m.sig" >/dev/null ||
    fail "signature does not verify"
sed -i 's/1\.3\.0/1.3.1/' "$m"
if openssl pkeyutl -verify -rawin -pubin -inkey "$pem" -in "$m" -sigfile "$m.sig" >/dev/null 2>&1; then
    fail "a changed manifest still verifies"
fi

if "$here/sign-manifest.sh" "$work/keys/sonora-update.key" "$m" --expect-pub "$(printf '0%.0s' {1..64})" \
    >/dev/null 2>&1; then
    fail "signed with a key the build does not trust"
fi
echo "test-update-manifest: ok"
