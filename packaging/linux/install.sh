#!/bin/sh
# Tarball installer: copies the unpacked tree (bin/ lib/ share/) under a
# prefix, then runs the same limits and group steps as the .deb postinst.
# It never installs distribution packages; it prints the command instead.
#
#   install.sh [--prefix DIR] [--uninstall [--purge]]
#
# Hooks: SONORA_ROOT (stage everything under a fake root), plus those of
# lib/limits.sh and lib/groups.sh.
set -e

here=$(cd "$(dirname "$0")" && pwd)
prefix=/usr/local
action=install
purge=0

usage() { sed -n '2,10p' "$0" | sed 's/^# \{0,1\}//'; }

while [ $# -gt 0 ]; do
    case "$1" in
        --prefix) [ $# -ge 2 ] || { usage >&2; exit 2; }; prefix=$2; shift 2 ;;
        --prefix=*) prefix=${1#--prefix=}; shift ;;
        --uninstall) action=uninstall; shift ;;
        --purge) purge=1; shift ;;
        -h|--help) usage; exit 0 ;;
        *) echo "install.sh: unknown option '$1'" >&2; usage >&2; exit 2 ;;
    esac
done

case "$prefix" in /*) ;; *) echo "install.sh: --prefix must be absolute" >&2; exit 2 ;; esac

dest="${SONORA_ROOT:-}$prefix"
manifest="$dest/share/sonora/install-manifest"

# shellcheck source=packaging/linux/lib/limits.sh
. "$here/lib/limits.sh"
# shellcheck source=packaging/linux/lib/groups.sh
. "$here/lib/groups.sh"

print_deps_hint() {
    echo "sonora: runtime dependencies are not installed by this script. Install them with one of:"
    echo "  Debian/Ubuntu: sudo apt install pipewire pipewire-jack libqt6widgets6 qt6-qpa-plugins libsndfile1 libnotify-bin"
    echo "  Fedora:        sudo dnf install pipewire pipewire-jack-audio-connection-kit qt6-qtbase-gui libsndfile libnotify"
    echo "  Arch:          sudo pacman -S pipewire pipewire-jack qt6-base libsndfile libnotify"
}

copy_tree() {
    mkdir -p "$dest/share/sonora"
    : > "$manifest.new"
    for top in bin lib share; do
        [ -d "$here/$top" ] || continue
        (cd "$here" && find "$top" -type f -o -type l) | while IFS= read -r f; do
            # The installer's own lib/ ships beside it, not under the prefix.
            case "$f" in lib/limits.sh|lib/groups.sh) continue ;; esac
            mkdir -p "$dest/$(dirname "$f")"
            if ! cmp -s "$here/$f" "$dest/$f" 2>/dev/null; then
                rm -f "$dest/$f"
                cp -P "$here/$f" "$dest/$f"
            fi
            printf '%s\n' "$f" >> "$manifest.new"
        done
    done
    # The lib is installed too, so the installed tree can uninstall itself.
    mkdir -p "$dest/share/sonora/lib"
    for f in limits.sh groups.sh; do
        cmp -s "$here/lib/$f" "$dest/share/sonora/lib/$f" || cp "$here/lib/$f" "$dest/share/sonora/lib/$f"
        printf '%s\n' "share/sonora/lib/$f" >> "$manifest.new"
    done
    sort -u "$manifest.new" > "$manifest.tmp" && rm -f "$manifest.new"
    if cmp -s "$manifest.tmp" "$manifest"; then rm -f "$manifest.tmp"; else mv -f "$manifest.tmp" "$manifest"; fi
}

do_install() {
    copy_tree
    sonora_limits_install "$dest/share/sonora/audio-stack/limits-audio.conf" || true
    sonora_groups_setup
    print_deps_hint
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
