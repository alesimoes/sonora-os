# shellcheck shell=sh
# Which user joins the audio group. Sourced by postinst and install.sh.
#
# Only one user is ever added: the one who ran sudo, else the single active
# logind session user. Anyone else is the admin's choice, so we print the
# command instead of guessing.
#
# Hooks: SONORA_USERMOD, SONORA_ID, SONORA_LOGINCTL (commands), or fakes on
# PATH. SONORA_GROUP overrides the group name (default audio).

sonora_group() { printf '%s\n' "${SONORA_GROUP:-audio}"; }

sonora_user_exists() {
    ${SONORA_ID:-id} -u "$1" >/dev/null 2>&1
}

sonora_user_is_root() {
    [ "$(${SONORA_ID:-id} -u "$1" 2>/dev/null)" = 0 ]
}

# Prints the single active non-root logind user, or nothing.
sonora_logind_user() {
    command -v "${SONORA_LOGINCTL:-loginctl}" >/dev/null 2>&1 || return 0
    users=$(${SONORA_LOGINCTL:-loginctl} list-users --no-legend 2>/dev/null \
        | awk '$1 != 0 && $2 != "" { print $2 }' | sort -u)
    [ -n "$users" ] || return 0
    [ "$(printf '%s\n' "$users" | wc -l)" -eq 1 ] || return 0
    printf '%s\n' "$users"
}

sonora_pick_user() {
    if [ -n "${SUDO_USER:-}" ] && sonora_user_exists "$SUDO_USER" \
        && ! sonora_user_is_root "$SUDO_USER"; then
        printf '%s\n' "$SUDO_USER"
        return 0
    fi
    u=$(sonora_logind_user)
    if [ -n "$u" ] && sonora_user_exists "$u" && ! sonora_user_is_root "$u"; then
        printf '%s\n' "$u"
    fi
}

sonora_in_group() {
    ${SONORA_ID:-id} -nG "$1" 2>/dev/null | tr ' ' '\n' | grep -qx "$(sonora_group)"
}

# Adds the chosen user to the group and prints what the user must do next.
sonora_groups_setup() {
    g=$(sonora_group)
    u=$(sonora_pick_user)
    if [ -z "$u" ]; then
        echo "sonora: no desktop user detected; nobody was added to '$g'."
        echo "sonora: to allow real-time audio, run:  sudo usermod -aG $g <your-user>"
        echo "sonora: then log out and log in again."
        return 0
    fi
    if sonora_in_group "$u"; then
        echo "sonora: user '$u' is already in '$g'."
        return 0
    fi
    if ${SONORA_USERMOD:-usermod} -aG "$g" "$u"; then
        echo "sonora: added user '$u' to group '$g'."
        echo "sonora: log out and log in again so real-time limits apply."
    else
        echo "sonora: could not add '$u' to '$g'; run:  sudo usermod -aG $g $u" >&2
    fi
}
