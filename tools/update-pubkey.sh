#!/usr/bin/env bash
# The public half of an Ed25519 key in hex (64 digits), the form
# -DSONORA_UPDATE_PUBLIC_KEYS takes (ADR-0344).
#
#   tools/update-pubkey.sh KEY.pem
set -euo pipefail
[[ $# -eq 1 ]] || { echo "usage: $0 KEY.pem" >&2; exit 1; }
# The DER SubjectPublicKeyInfo of an Ed25519 key ends with the 32 raw bytes.
openssl pkey -in "$1" -pubout -outform DER | tail -c 32 | od -An -v -tx1 | tr -d ' \n'
echo
