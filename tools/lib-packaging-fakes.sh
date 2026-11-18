# shellcheck shell=bash
# Sourced by the packaging tests: fake id, usermod, loginctl and a tiny
# assert kit. Everything lives under $T, so no test can touch the real system.

pass=0
fail=0
ok() { pass=$((pass + 1)); }
bad() { echo "FAIL: $*" >&2; fail=$((fail + 1)); }
check() { # check DESCRIPTION CMD...
  local d="$1"; shift
  if "$@"; then ok; else bad "$d"; fi
}
contains() { grep -qF -- "$2" "$1"; }
lacks() { ! grep -qF -- "$2" "$1"; }
refuses() { ! "$@" >/dev/null 2>&1; }
finish() {
  echo "$(basename "$0"): $pass passed, $fail failed"
  [[ "$fail" -eq 0 ]]
}

# make_fakes DIR: $DIR/users is "name uid group group..." per line,
# $DIR/loginctl is the output of `loginctl list-users --no-legend`.
make_fakes() {
  local d="$1"
  mkdir -p "$d/bin"
  : > "$d/users"
  : > "$d/loginctl"
  : > "$d/usermod.log"
  cat > "$d/bin/id" <<FAKE
#!/bin/sh
flag=\$1; name=\$2
line=\$(awk -v n="\$name" '\$1 == n' "$d/users")
[ -n "\$line" ] || exit 1
case "\$flag" in
  -u) echo "\$line" | awk '{print \$2}' ;;
  -nG) echo "\$line" | cut -d' ' -f3- ;;
esac
FAKE
  cat > "$d/bin/usermod" <<FAKE
#!/bin/sh
# usermod -aG GROUP USER
echo "\$*" >> "$d/usermod.log"
sed -i "/^\$3 /s/\$/ \$2/" "$d/users"
FAKE
  cat > "$d/bin/loginctl" <<FAKE
#!/bin/sh
cat "$d/loginctl"
FAKE
  chmod +x "$d/bin/id" "$d/bin/usermod" "$d/bin/loginctl"
}
