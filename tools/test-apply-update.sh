#!/usr/bin/env bash
# Pure test of packaging/linux/sonora-apply-update: unprivileged, temp roots,
# a throwaway Ed25519 key, real tiny .debs, fake apt-get and dpkg-query. No
# network, no root, no real package is installed. Label: packaging.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
HELPER="$ROOT/packaging/linux/sonora-apply-update"

for tool in openssl python3 dpkg-deb dpkg sha256sum; do
    command -v "$tool" >/dev/null || { echo "SKIP: $tool missing"; exit 77; }
done
[ "$(id -u)" != 0 ] || { echo "SKIP: test mode is refused as root"; exit 77; }

T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
fails=0
check() { # check NAME EXPECTED_EXIT ACTUAL_EXIT
    if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1: exit $3, wanted $2"; sed 's/^/     /' "$T/out"; fails=$((fails + 1)); fi
}
check_eq() { # check_eq NAME WANT GOT
    if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1: '$3', wanted '$2'"; fails=$((fails + 1)); fi
}

mkdir -p "$T/bin" "$T/state" "$T/keys" "$T/cache" "$T/in"
# Fake apt-get: "installs" by recording the version; fails for $FAIL_VERSION
# the way a failing postinst would.
cat > "$T/bin/apt-get" <<'EOF'
#!/bin/sh
for a; do pkg=$a; done
v=$(dpkg-deb -f "$pkg" Version)
echo "apt-get $v" >> "$FAKE_LOG"
[ "$v" = "${FAIL_VERSION:-}" ] && exit 100
echo "$v" > "$FAKE_INSTALLED"
EOF
cat > "$T/bin/dpkg-query" <<'EOF'
#!/bin/sh
[ -s "$FAKE_INSTALLED" ] || exit 1
printf '%s' "$(cat "$FAKE_INSTALLED")"
EOF
chmod +x "$T/bin/apt-get" "$T/bin/dpkg-query"

export PATH="$T/bin:$PATH" SONORA_APPLY_TESTING=1 SONORA_APPLY_STATE="$T/state" \
       SONORA_APPLY_KEYS="$T/keys" SONORA_APPLY_APT_CACHE="$T/cache" \
       SONORA_APPLY_TODAY=2026-11-22 FAKE_LOG="$T/apt.log" FAKE_INSTALLED="$T/installed"

openssl genpkey -algorithm ed25519 -out "$T/priv.pem" 2>/dev/null
openssl pkey -in "$T/priv.pem" -pubout -out "$T/keys/release.pem"
openssl genpkey -algorithm ed25519 -out "$T/other.pem" 2>/dev/null

make_deb() { # make_deb NAME VERSION -> $T/in/NAME_VERSION.deb
    local d="$T/build/$1_$2"
    mkdir -p "$d/DEBIAN"
    printf 'Package: %s\nVersion: %s\nArchitecture: amd64\nMaintainer: t <t@t>\nDescription: t\n' "$1" "$2" > "$d/DEBIAN/control"
    dpkg-deb --root-owner-group -b "$d" "$T/in/$1_$2.deb" >/dev/null
}
# sign_manifest DEB VERSION [EXPIRES] [KEY] [SHA] -> $T/in/m.json, $T/in/m.sig
sign_manifest() {
    local sha=${5:-$(sha256sum "$1" | cut -d' ' -f1)} size
    size=$(stat -c %s "$1")
    printf '{"schema":1,"product":"sonora","channel":"stable","issued":"2026-11-20","expires":"%s","latest":{"version":"%s","build_id":"x","notes_url":"https://e/n","min_supported":"1.0.0"},"revoked":[],"artifacts":[{"kind":"deb","arch":"amd64","url":"https://e/p.deb","sha256":"%s","size":%s}]}' \
        "${3:-2027-02-22}" "$2" "$sha" "$size" > "$T/in/m.json"
    openssl pkeyutl -sign -inkey "${4:-$T/priv.pem}" -rawin -in "$T/in/m.json" -out "$T/in/m.sig"
}
run() { set +e; "$HELPER" "$@" > "$T/out" 2>&1; rc=$?; set -e; }
installed() { cat "$T/installed" 2>/dev/null || true; }

make_deb sonora 1.2.0
make_deb sonora 1.3.0
make_deb sonora 1.4.0
make_deb other 1.3.0
echo 1.2.0 > "$T/installed"
cp "$T/in/sonora_1.2.0.deb" "$T/cache/sonora_1.2.0_amd64.deb"

# --- refusals: nothing reaches apt-get
: > "$T/apt.log"
sign_manifest "$T/in/sonora_1.3.0.deb" 1.3.0 2027-02-22 "$T/other.pem"
run install "$T/in/sonora_1.3.0.deb" "$T/in/m.json" "$T/in/m.sig"
check "manifest signed by an unknown key is refused" 2 "$rc"

sign_manifest "$T/in/sonora_1.3.0.deb" 1.3.0
printf ' ' >> "$T/in/m.json"
run install "$T/in/sonora_1.3.0.deb" "$T/in/m.json" "$T/in/m.sig"
check "manifest changed after signing is refused" 2 "$rc"

# The interface lies: it hands a package whose hash the manifest does not
# carry. The helper checks it itself.
sign_manifest "$T/in/sonora_1.3.0.deb" 1.3.0
cp "$T/in/sonora_1.3.0.deb" "$T/in/tampered.deb"
printf 'X' | dd of="$T/in/tampered.deb" bs=1 seek=100 conv=notrunc 2>/dev/null
run install "$T/in/tampered.deb" "$T/in/m.json" "$T/in/m.sig"
check "tampered package is refused" 2 "$rc"

sign_manifest "$T/in/sonora_1.3.0.deb" 1.3.0 2026-11-01
run install "$T/in/sonora_1.3.0.deb" "$T/in/m.json" "$T/in/m.sig"
check "expired manifest is refused" 2 "$rc"

sign_manifest "$T/in/other_1.3.0.deb" 1.3.0
run install "$T/in/other_1.3.0.deb" "$T/in/m.json" "$T/in/m.sig"
check "another package is refused" 2 "$rc"

sign_manifest "$T/in/sonora_1.3.0.deb" 1.4.0
run install "$T/in/sonora_1.3.0.deb" "$T/in/m.json" "$T/in/m.sig"
check "package version differing from the manifest is refused" 2 "$rc"

sign_manifest "$T/in/sonora_1.2.0.deb" 1.2.0
run install "$T/in/sonora_1.2.0.deb" "$T/in/m.json" "$T/in/m.sig"
check "same or older version is refused" 2 "$rc"

sign_manifest "$T/in/sonora_1.3.0.deb" 1.3.0
ln -s "$T/in/sonora_1.3.0.deb" "$T/in/link.deb"
run install "$T/in/link.deb" "$T/in/m.json" "$T/in/m.sig"
check "package given as a symlink is refused" 2 "$rc"

mv "$T/keys/release.pem" "$T/release.pem"
run install "$T/in/sonora_1.3.0.deb" "$T/in/m.json" "$T/in/m.sig"
check "no key installed refuses" 2 "$rc"
mv "$T/release.pem" "$T/keys/release.pem"

check_eq "no refusal reached apt-get" "" "$(cat "$T/apt.log")"
check_eq "refusals left the installed version" 1.2.0 "$(installed)"

run rollback
check "rollback without a kept version is refused" 2 "$rc"

# --- a good package installs and keeps the old one for rollback
sign_manifest "$T/in/sonora_1.3.0.deb" 1.3.0
run install "$T/in/sonora_1.3.0.deb" "$T/in/m.json" "$T/in/m.sig"
check "good package installs" 0 "$rc"
check_eq "installed version after the update" 1.3.0 "$(installed)"
check_eq "previous kept from apt's cache" 1.2.0 "$(dpkg-deb -f "$T/state/previous.deb" Version)"
check_eq "no staging directory left" "" "$(find "$T/state" -name 'staging.*')"

# --- a failing postinst puts the previous version back
sign_manifest "$T/in/sonora_1.4.0.deb" 1.4.0
FAIL_VERSION=1.4.0 run install "$T/in/sonora_1.4.0.deb" "$T/in/m.json" "$T/in/m.sig"
check "failed install reverts" 3 "$rc"
check_eq "previous version restored after the failure" 1.3.0 "$(installed)"

# --- explicit rollback after a good update, and back again
rm -f "$T/state/previous.deb" "$T/state/current.deb"
echo 1.2.0 > "$T/installed"
sign_manifest "$T/in/sonora_1.3.0.deb" 1.3.0
run install "$T/in/sonora_1.3.0.deb" "$T/in/m.json" "$T/in/m.sig"
check "update before rollback" 0 "$rc"
run rollback
check "rollback succeeds" 0 "$rc"
check_eq "rollback restores the previous version" 1.2.0 "$(installed)"
run rollback
check "second rollback returns to the newer version" 0 "$rc"
check_eq "version after the second rollback" 1.3.0 "$(installed)"

run bogus
check "unknown command is a usage error" 64 "$rc"

[ "$fails" = 0 ] || { echo "$fails failed"; exit 1; }
echo "all passed"
