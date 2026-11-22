#!/usr/bin/env bash
# Makes the Ed25519 key that signs Sonora's update manifest (ADR-0344).
# Run it once, OFFLINE, on the owner's machine; the private key never enters
# the repository, CI or any server (docs/update-publishing.md).
#
#   tools/update-keygen.sh DIR      writes DIR/sonora-update.key (mode 600)
#                                   and prints the public key in hex, the
#                                   value for -DSONORA_UPDATE_PUBLIC_KEYS
set -euo pipefail

die() { echo "update-keygen: $*" >&2; exit 1; }

[[ $# -eq 1 ]] || die "usage: $0 DIR"
dir=$1
mkdir -p "$dir"
if git -C "$dir" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
    die "$dir is inside a git work tree; keep the private key out of every repository"
fi
key="$dir/sonora-update.key"
[[ ! -e "$key" ]] || die "$key exists; refusing to overwrite a signing key"
command -v openssl >/dev/null || die "openssl (the command-line tool) is needed"

umask 077
openssl genpkey -algorithm ed25519 -out "$key"
chmod 600 "$key"
"$(dirname "$0")/update-pubkey.sh" "$key"
