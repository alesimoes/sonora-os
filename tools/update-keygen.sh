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

# Judged on the physical path and before anything is created. git alone cannot
# decide: it is missing from CI's build images and refuses a checkout owned by
# another user, and both look like "not a repository".
dir=$(realpath -m -- "$1") || die "cannot resolve $1"
refuse() { die "$dir is inside a $1; keep the private key out of every repository"; }

existing=
probe=$dir
while :; do
    if [[ -e $probe/.git || -L $probe/.git ]]; then refuse "git repository"; fi
    if [[ -z $existing && -d $probe ]]; then existing=$probe; fi
    [[ $probe != / ]] || break
    probe=$(dirname -- "$probe")
done
# Still ask git: it also knows work trees with no .git entry above them.
if git -C "$existing" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
    refuse "git work tree"
fi

mkdir -p -- "$dir"
key="$dir/sonora-update.key"
# openssl would follow a link, to wherever it points.
[[ ! -L "$key" ]] || die "$key is a symbolic link; refusing to write a signing key through it"
[[ ! -e "$key" ]] || die "$key exists; refusing to overwrite a signing key"
command -v openssl >/dev/null || die "openssl (the command-line tool) is needed"

umask 077
openssl genpkey -algorithm ed25519 -out "$key"
chmod 600 "$key"
"$(dirname "$0")/update-pubkey.sh" "$key"
