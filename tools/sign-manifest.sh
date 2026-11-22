#!/usr/bin/env bash
# Signs an update manifest (ADR-0344): a detached raw Ed25519 signature over
# the exact bytes of manifest.json, written to manifest.json.sig, then
# checked with the public key before anything is published. Run it on the
# owner's machine, where the key is; never in CI.
#
#   tools/sign-manifest.sh KEY.pem MANIFEST.json [--expect-pub HEX]
#
# --expect-pub refuses to sign when the key is not the one the release's
# build trusts (one of its SONORA_UPDATE_PUBLIC_KEYS).
set -euo pipefail

die() { echo "sign-manifest: $*" >&2; exit 1; }

[[ $# -eq 2 || $# -eq 4 ]] || die "usage: $0 KEY.pem MANIFEST.json [--expect-pub HEX]"
key=$1
manifest=$2
expect=""
if [[ $# -eq 4 ]]; then
    [[ $3 == --expect-pub ]] || die "unknown option $3"
    expect=$4
fi
[[ -f $key ]] || die "no key at $key"
[[ -f $manifest ]] || die "no manifest at $manifest"
size=$(wc -c <"$manifest")
(( size <= 65536 )) || die "the manifest is $size bytes; the app refuses more than 64 KiB"

pub=$("$(dirname "$0")/update-pubkey.sh" "$key")
if [[ -n $expect && $pub != "$expect" ]]; then
    die "this key's public half is $pub, not the expected $expect"
fi

openssl pkeyutl -sign -rawin -inkey "$key" -in "$manifest" -out "$manifest.sig"
pem=$(mktemp)
trap 'rm -f "$pem"' EXIT
openssl pkey -in "$key" -pubout -out "$pem"
openssl pkeyutl -verify -rawin -pubin -inkey "$pem" -in "$manifest" -sigfile "$manifest.sig" >/dev/null ||
    die "the signature did not verify"
echo "signed $manifest with key $pub"
