#!/usr/bin/env bash
# Remove Sonora from a Debian or Ubuntu desktop: the .deb package and the
# per-user leftovers of an older local install (~/.local). Your sessions and
# takes are never touched.
#
#   tools/uninstall-sonora.sh           # remove the package and the leftovers
#   tools/uninstall-sonora.sh --purge   # also remove the real-time limits file
#   tools/uninstall-sonora.sh --yes     # do not ask for confirmation
#
# Root is needed only for the package; the script asks through pkexec (a
# graphical password box) when there is a desktop, otherwise through sudo.
set -euo pipefail

purge=0
assume_yes=0
for arg in "$@"; do
  case "$arg" in
    --purge) purge=1 ;;
    --yes|-y) assume_yes=1 ;;
    -h|--help) sed -n '2,10p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "uninstall-sonora: unknown option $arg (see --help)" >&2; exit 2 ;;
  esac
done

data="${XDG_DATA_HOME:-$HOME/.local/share}"
leftovers=(
  "$HOME/.local/bin/sonora"
  "$data/applications/sonora-ui.desktop"
  "$data/applications/org.sonora.Sonora.desktop"
  "$data/icons/hicolor/scalable/apps/sonora-ui.svg"
  "$data/icons/hicolor/scalable/apps/org.sonora.Sonora.svg"
)

run_root() {
  if [[ $EUID -eq 0 ]]; then
    "$@"
  elif [[ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]] && command -v pkexec >/dev/null; then
    pkexec "$@"
  else
    sudo "$@"
  fi
}

have_pkg=0
dpkg -s sonora >/dev/null 2>&1 && have_pkg=1

echo "This will remove:"
[[ $have_pkg -eq 1 ]] && echo "  - the 'sonora' package$([[ $purge -eq 1 ]] && echo ' (purge, including the limits file)')"
for f in "${leftovers[@]}"; do [[ -e "$f" ]] && echo "  - $f"; done
echo "Your sessions and recorded takes are not touched."

if [[ $assume_yes -eq 0 ]]; then
  read -r -p "Continue? [y/N] " answer
  [[ "$answer" =~ ^[yY]$ ]] || { echo "Cancelled."; exit 0; }
fi

if [[ $have_pkg -eq 1 ]]; then
  action=remove
  [[ $purge -eq 1 ]] && action=purge
  run_root apt-get "$action" -y sonora
else
  echo "Package 'sonora' is not installed; skipping it."
fi

for f in "${leftovers[@]}"; do rm -f -- "$f"; done

# Refresh the menu and icon caches so no stale entry stays behind.
command -v update-desktop-database >/dev/null && update-desktop-database "$data/applications" 2>/dev/null || true
command -v gtk-update-icon-cache >/dev/null && gtk-update-icon-cache -f -t "$data/icons/hicolor" 2>/dev/null || true

echo "Sonora removed. Log out and in again if an old icon is still in the menu."
