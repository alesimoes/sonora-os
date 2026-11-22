#!/bin/sh
# Tarball installer: copies the unpacked usr/ tree (bin lib share, next to
# this script, as CPack lays it out) under a
# prefix, then runs the same limits and group steps as the .deb postinst.
# It never installs distribution packages on its own; it prints the command.
# Only the optional yt-dlp and ffmpeg (ADR-0350) are offered, with apt, as root,
# after a y/N answer or --with-deps.
#
#   install.sh [--prefix DIR] [--with-deps] [--uninstall [--purge]]
#
# Hooks: SONORA_ROOT (stage everything under a fake root), plus those of
# usr/share/sonora/lib/limits.sh and groups.sh.
set -e

here=$(cd "$(dirname "$0")" && pwd)
src="$here/usr"
prefix=/usr/local
action=install
purge=0
with_deps=0

usage() { sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'; }

while [ $# -gt 0 ]; do
    case "$1" in
        --prefix) [ $# -ge 2 ] || { usage >&2; exit 2; }; prefix=$2; shift 2 ;;
        --prefix=*) prefix=${1#--prefix=}; shift ;;
        --uninstall) action=uninstall; shift ;;
        --with-deps) with_deps=1; shift ;;
        --purge) purge=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) echo "install.sh: unknown option '$1'" >&2; usage >&2; exit 2 ;;
    esac
done

case "$prefix" in /*) ;; *) echo "install.sh: --prefix must be absolute" >&2; exit 2 ;; esac

dest="${SONORA_ROOT:-}$prefix"
manifest="$dest/share/sonora/install-manifest"

[ -d "$src" ] || { echo "install.sh: $src not found; run it from the unpacked tarball, next to usr/" >&2; exit 1; }
# shellcheck source=packaging/linux/lib/limits.sh
. "$src/share/sonora/lib/limits.sh"
# shellcheck source=packaging/linux/lib/groups.sh
. "$src/share/sonora/lib/groups.sh"

print_deps_hint() {
    echo "sonora: runtime dependencies are not installed by this script. Install them with one of:"
    echo "  Debian/Ubuntu: sudo apt install pipewire pipewire-jack libqt6widgets6 qt6-qpa-plugins libsndfile1 libnotify-bin libssl3 ca-certificates"
    echo "  Fedora:        sudo dnf install pipewire pipewire-jack-audio-connection-kit qt6-qtbase-gui libsndfile libnotify openssl-libs ca-certificates"
    echo "  Arch:          sudo pacman -S pipewire pipewire-jack qt6-base libsndfile libnotify openssl-libs ca-certificates"
}

# Optional online-reference tools (ADR-0350). Same consent as the rest of the
# script: only with apt, only as root, and only when the user passes --with-deps
# or answers y on a terminal; never under SONORA_ROOT (a staging tree).
install_refx_tools() {
    command -v apt-get >/dev/null 2>&1 || return 0
    [ -z "${SONORA_ROOT:-}" ] || return 0
    [ "$(id -u)" -eq 0 ] || { echo "sonora: for online references run: sudo apt install yt-dlp ffmpeg"; return 0; }
    if [ "$with_deps" -ne 1 ]; then
        [ -t 0 ] || { echo "sonora: for online references run: sudo apt install yt-dlp ffmpeg"; return 0; }
        printf 'Install yt-dlp and ffmpeg (optional, online references, off by default)? [y/N] '
        read -r ans || ans=n
        case "$ans" in y|Y|yes) ;; *) return 0 ;; esac
    fi
    apt-get install -y yt-dlp ffmpeg || echo "sonora: could not install yt-dlp/ffmpeg; the app works without them"
}

copy_tree() {
    mkdir -p "$dest/share/sonora"
    : > "$manifest.new"
    for top in bin lib share; do
        [ -d "$src/$top" ] || continue
        (cd "$src" && find "$top" -type f -o -type l) | while IFS= read -r f; do
            mkdir -p "$dest/$(dirname "$f")"
            if ! cmp -s "$src/$f" "$dest/$f" 2>/dev/null; then
                rm -f "$dest/$f"
                cp -P "$src/$f" "$dest/$f"
            fi
            printf '%s\n' "$f" >> "$manifest.new"
        done
    done
    sort -u "$manifest.new" > "$manifest.tmp" && rm -f "$manifest.new"
    if cmp -s "$manifest.tmp" "$manifest"; then rm -f "$manifest.tmp"; else mv -f "$manifest.tmp" "$manifest"; fi
}

do_install() {
    copy_tree
    sonora_limits_install "$dest/share/sonora/audio-stack/limits-audio.conf" || true
    sonora_groups_setup
    print_deps_hint
    install_refx_tools
    echo "sonora: installed under $prefix"
}

do_uninstall() {
    if [ -r "$manifest" ]; then
        while IFS= read -r f; do
            rm -f "$dest/$f"
            d=$(dirname "$dest/$f")
            while [ "$d" != "$dest" ] && rmdir "$d" 2>/dev/null; do d=$(dirname "$d"); done
        done < "$manifest"
        rm -f "$manifest"
        rmdir "$dest/share/sonora" 2>/dev/null || true
    else
        echo "install.sh: no install manifest under $prefix; nothing removed" >&2
    fi
    [ "$purge" -eq 1 ] && sonora_limits_remove
    echo "sonora: removed from $prefix (group membership and home directories untouched)"
}

if [ "$action" = install ]; then do_install; else do_uninstall; fi
