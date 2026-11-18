#!/usr/bin/env bash
# Pure test of packaging/linux postinst, prerm, postrm and install.sh: a temp
# root, fake id/usermod/loginctl, never sudo, /etc or a real group.
# Label: packaging (ctest -L packaging).
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# shellcheck source=tools/lib-packaging-fakes.sh
source "$ROOT/tools/lib-packaging-fakes.sh"
PK="$ROOT/packaging/linux"

T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
make_fakes "$T"

export SONORA_ID="$T/bin/id" SONORA_USERMOD="$T/bin/usermod" SONORA_LOGINCTL="$T/bin/loginctl"
unset SUDO_USER || true

LIMITS_REL=etc/security/limits.d/95-sonora-audio.conf
rejects_bogus() { ! SONORA_ROOT="$R" sh "$1" bogus >/dev/null 2>&1; }

# stage_root NAME: a fake root with the files the .deb would unpack.
stage_root() {
  local r="$T/$1"
  mkdir -p "$r/usr/share/sonora/lib" "$r/usr/share/sonora/audio-stack"
  cp "$PK/lib/limits.sh" "$PK/lib/groups.sh" "$r/usr/share/sonora/lib/"
  cp "$ROOT/audio-stack/limits-audio.conf" "$r/usr/share/sonora/audio-stack/"
  echo "$r"
}
reset_users() {
  printf 'alice 1000 alice users\nbob 1001 bob users\nroot 0 root\n' > "$T/users"
  : > "$T/loginctl"; : > "$T/usermod.log"
}
run() { # run ROOT SCRIPT ARG [OLDVERSION] -> output in $T/out
  SONORA_ROOT="$1" sh "$PK/$2" "$3" ${4:+"$4"} > "$T/out" 2>&1
}

# --- an upgrade (configure with an old version) leaves group membership alone
reset_users
R="$(stage_root r0)"
SUDO_USER=alice run "$R" postinst configure 1.0
check "upgrade: no usermod" test ! -s "$T/usermod.log"
check "upgrade: limits file still installed" test -f "$R/$LIMITS_REL"

# --- postinst twice is a no-op, file is byte-equal to the source
reset_users
R="$(stage_root r1)"
SUDO_USER=alice run "$R" postinst configure
check "limits file installed" test -f "$R/$LIMITS_REL"
check "limits byte-equal" cmp -s "$R/$LIMITS_REL" "$ROOT/audio-stack/limits-audio.conf"
check "alice added to audio" grep -qx -- "-aG audio alice" "$T/usermod.log"
check "bob untouched" lacks "$T/usermod.log" "bob"
sum1="$(sha256sum "$R/$LIMITS_REL" "$R/var/lib/sonora/limits.sha256")"
mt1="$(stat -c %Y "$R/$LIMITS_REL")"
: > "$T/usermod.log"
SUDO_USER=alice run "$R" postinst configure
check "second run: no usermod" test ! -s "$T/usermod.log"
check "second run: says already in group" contains "$T/out" "already in 'audio'"
check "second run: files unchanged" test "$sum1" = "$(sha256sum "$R/$LIMITS_REL" "$R/var/lib/sonora/limits.sha256")"
check "second run: file not rewritten" test "$mt1" = "$(stat -c %Y "$R/$LIMITS_REL")"
check "no tmp file left" test ! -e "$R/$LIMITS_REL.sonora-tmp"

# --- user selection
reset_users
R="$(stage_root r2)"
printf '1000 alice\n' > "$T/loginctl"
run "$R" postinst configure
check "single logind user chosen" grep -qx -- "-aG audio alice" "$T/usermod.log"

reset_users; : > "$T/usermod.log"
printf '1000 alice\n1001 bob\n' > "$T/loginctl"
run "$R" postinst configure
check "two logind users: nobody added" test ! -s "$T/usermod.log"
check "two logind users: prints the command" contains "$T/out" "sudo usermod -aG audio <your-user>"

reset_users
printf '0 root\n' > "$T/loginctl"
SUDO_USER=root run "$R" postinst configure
check "root session and SUDO_USER=root: nobody added" test ! -s "$T/usermod.log"

reset_users
SUDO_USER=nobody run "$R" postinst configure
check "unknown SUDO_USER: nobody added, exit 0" test ! -s "$T/usermod.log"

reset_users
SUDO_USER=bob run "$R" postinst configure
check "SUDO_USER wins" grep -qx -- "-aG audio bob" "$T/usermod.log"
check "alice not added when bob sudo" lacks "$T/usermod.log" "alice"

# --- missing limits source does not fail the package
reset_users
R="$(stage_root r3)"
rm "$R/usr/share/sonora/audio-stack/limits-audio.conf"
check "missing source: postinst still exits 0" env SONORA_ROOT="$R" sh "$PK/postinst" configure
check "missing source: no limits file" test ! -e "$R/$LIMITS_REL"
check "postinst rejects unknown action" rejects_bogus "$PK/postinst"

# --- upgrade keeps an admin edit; purge keeps it too
reset_users
R="$(stage_root r4)"
SUDO_USER=alice run "$R" postinst configure
echo "@audio - rtprio 50" >> "$R/$LIMITS_REL"
edited="$(sha256sum "$R/$LIMITS_REL")"
SUDO_USER=alice run "$R" postinst configure
check "edited file kept on upgrade" test "$edited" = "$(sha256sum "$R/$LIMITS_REL")"
check "upgrade says it was edited" contains "$T/out" "edited locally"
run "$R" prerm remove
run "$R" postrm remove
check "edited file kept on remove" test -f "$R/$LIMITS_REL"
run "$R" postrm purge
check "edited file kept on purge" test "$edited" = "$(sha256sum "$R/$LIMITS_REL")"
check "purge tells it was edited" contains "$T/out" "edited locally"
check "stamp removed on purge" test ! -e "$R/var/lib/sonora/limits.sha256"

# --- unchanged file removed on purge; groups and home untouched
reset_users
R="$(stage_root r5)"
mkdir -p "$T/home/alice"; : > "$T/home/alice/keep"
SUDO_USER=alice run "$R" postinst configure
users_after_install="$(cat "$T/users")"
run "$R" postrm remove
check "plain remove keeps limits file" test -f "$R/$LIMITS_REL"
run "$R" postrm purge
check "unchanged file removed on purge" test ! -e "$R/$LIMITS_REL"
check "stamp dir removed" test ! -d "$R/var/lib/sonora"
check "purge leaves group membership" test "$users_after_install" = "$(cat "$T/users")"
check "purge never calls usermod again" test "$(wc -l < "$T/usermod.log")" -eq 1
check "home untouched" test -f "$T/home/alice/keep"
check "postrm rejects unknown action" rejects_bogus "$PK/postrm"

# --- install.sh from an unpacked tarball tree
reset_users
TB="$T/tarball"
# The real CPack layout: install.sh at the top, beside usr/ (cmake/SonoraPackaging.cmake).
mkdir -p "$TB/usr/bin" "$TB/usr/lib/sonora" "$TB/usr/share/sonora/lib" "$TB/usr/share/sonora/audio-stack"
cp "$PK/install.sh" "$TB/"
cp "$PK/lib/limits.sh" "$PK/lib/groups.sh" "$TB/usr/share/sonora/lib/"
cp "$ROOT/audio-stack/limits-audio.conf" "$TB/usr/share/sonora/audio-stack/"
printf '#!/bin/sh\n' > "$TB/usr/bin/sonora"; chmod +x "$TB/usr/bin/sonora"
IR="$T/iroot"; mkdir -p "$IR"
SUDO_USER=alice SONORA_ROOT="$IR" sh "$TB/install.sh" --prefix /opt/s > "$T/out" 2>&1
check "install.sh copies the launcher" test -x "$IR/opt/s/bin/sonora"
check "install.sh writes limits, byte-equal" cmp -s "$IR/$LIMITS_REL" "$ROOT/audio-stack/limits-audio.conf"
check "install.sh adds alice" grep -qx -- "-aG audio alice" "$T/usermod.log"
check "install.sh writes a manifest" test -s "$IR/opt/s/share/sonora/install-manifest"
check "install.sh prints the deps hint" contains "$T/out" "sudo apt install"
: > "$T/usermod.log"
SUDO_USER=alice SONORA_ROOT="$IR" sh "$TB/install.sh" --prefix /opt/s > "$T/out" 2>&1
check "install.sh twice: no usermod" test ! -s "$T/usermod.log"
SONORA_ROOT="$IR" sh "$TB/install.sh" --prefix /opt/s --uninstall > "$T/out" 2>&1
check "uninstall removes the launcher" test ! -e "$IR/opt/s/bin/sonora"
check "uninstall keeps the limits file" test -f "$IR/$LIMITS_REL"
SONORA_ROOT="$IR" sh "$TB/install.sh" --prefix /opt/s --uninstall --purge > "$T/out" 2>&1
check "uninstall --purge removes unchanged limits" test ! -e "$IR/$LIMITS_REL"
check "install.sh rejects relative prefix" refuses sh "$TB/install.sh" --prefix rel

finish
