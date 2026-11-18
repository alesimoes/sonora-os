# shellcheck shell=sh
# Real-time limits file for the audio group. Sourced by postinst and install.sh.
# POSIX sh: dpkg runs maintainer scripts with /bin/sh.
#
# Hooks (tests never touch the real system):
#   SONORA_ROOT       prefix for every system path (default empty = /)
#   SONORA_SHA256     checksum command (default sha256sum)

SONORA_LIMITS_NAME=95-sonora-audio.conf

sonora_limits_path() {
    printf '%s/etc/security/limits.d/%s\n' "${SONORA_ROOT:-}" "$SONORA_LIMITS_NAME"
}

# The stamp records the checksum of what we wrote, so purge can tell an admin
# edit apart after the shipped source copy is already gone.
sonora_limits_stamp() {
    printf '%s/var/lib/sonora/limits.sha256\n' "${SONORA_ROOT:-}"
}

sonora_sha() {
    ${SONORA_SHA256:-sha256sum} "$1" | cut -d' ' -f1
}

# Installs $1 as the limits file. An admin-edited copy (checksum differs from
# the one we last wrote) is kept and reported, never overwritten.
sonora_limits_install() {
    src=$1
    dst=$(sonora_limits_path)
    stamp=$(sonora_limits_stamp)
    if [ ! -r "$src" ]; then
        echo "sonora: limits source $src missing; real-time limits not installed" >&2
        return 1
    fi
    new_sum=$(sonora_sha "$src")
    if [ -e "$dst" ]; then
        cur_sum=$(sonora_sha "$dst")
        [ "$cur_sum" = "$new_sum" ] && { sonora_limits_write_stamp "$new_sum"; return 0; }
        old_sum=$(cat "$stamp" 2>/dev/null || true)
        if [ "$cur_sum" != "$old_sum" ]; then
            echo "sonora: $dst was edited locally; keeping it (new version: $src)"
            return 0
        fi
    fi
    mkdir -p "$(dirname "$dst")"
    tmp="$dst.sonora-tmp"
    cp "$src" "$tmp" && chmod 0644 "$tmp" && mv -f "$tmp" "$dst"
    sonora_limits_write_stamp "$new_sum"
}

sonora_limits_write_stamp() {
    stamp=$(sonora_limits_stamp)
    [ "$(cat "$stamp" 2>/dev/null || true)" = "$1" ] && return 0
    mkdir -p "$(dirname "$stamp")"
    printf '%s\n' "$1" > "$stamp"
}

# Removes the limits file only if it is still what we wrote.
sonora_limits_remove() {
    dst=$(sonora_limits_path)
    stamp=$(sonora_limits_stamp)
    if [ -e "$dst" ]; then
        if [ "$(sonora_sha "$dst")" = "$(cat "$stamp" 2>/dev/null || true)" ]; then
            rm -f "$dst"
        else
            echo "sonora: $dst was edited locally; leaving it in place"
        fi
    fi
    rm -f "$stamp"
    rmdir "$(dirname "$stamp")" 2>/dev/null || true
}
