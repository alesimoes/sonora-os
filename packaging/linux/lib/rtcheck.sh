#!/usr/bin/env bash
# Sourced, never run: the real-time readiness check shared by the dev
# launcher (tools/run-sonora.sh) and the installed one (packaging/linux/sonora).
# Fail loud at start-up beats xruns during a take (plan system.install.desktop_deb).
#
# Test hook: SONORA_LIMITS_PROBE names an executable called as
#   $SONORA_LIMITS_PROBE memlock|rtprio|groups|user
# that prints the value in place of ulimit -l, ulimit -r, id -nG, id -un.
# SONORA_LIMITS_FILE overrides /etc/security/limits.d/95-sonora-audio.conf.

RTCHECK_MIN_RTPRIO=95
RTCHECK_LIMITS_FILE_DEFAULT=/etc/security/limits.d/95-sonora-audio.conf

rtcheck_probe() {
  if [[ -n "${SONORA_LIMITS_PROBE:-}" ]]; then
    "$SONORA_LIMITS_PROBE" "$1"
    return
  fi
  case "$1" in
    memlock) ulimit -l ;;
    rtprio) ulimit -r ;;
    groups) id -nG ;;
    user) id -un ;;
  esac
}

# Sets RTCHECK_PROBLEMS (array of one-line problems) and RTCHECK_FIX (the
# exact commands to run); returns 0 when nothing is missing.
rtcheck_scan() {
  RTCHECK_PROBLEMS=()
  RTCHECK_FIX=()
  local memlock rtprio groups user limits_file
  memlock="$(rtcheck_probe memlock)"
  rtprio="$(rtcheck_probe rtprio)"
  groups="$(rtcheck_probe groups)"
  user="$(rtcheck_probe user)"
  limits_file="${SONORA_LIMITS_FILE:-$RTCHECK_LIMITS_FILE_DEFAULT}"

  # Only the effective limits decide: Arch's realtime-privileges or Ubuntu's
  # own limits.d/audio.conf give the same limits without our file or group.
  # The group and the file are hints, added to the fix only when a limit fails.
  if [[ "$memlock" != unlimited ]]; then
    RTCHECK_PROBLEMS+=("locked memory (ulimit -l) is $memlock, not unlimited")
  fi
  if [[ "$rtprio" == unlimited ]]; then
    :
  elif [[ ! "$rtprio" =~ ^[0-9]+$ ]] || (( rtprio < RTCHECK_MIN_RTPRIO )); then
    RTCHECK_PROBLEMS+=("real-time priority (ulimit -r) is $rtprio, need $RTCHECK_MIN_RTPRIO or more")
  fi
  if (( ${#RTCHECK_PROBLEMS[@]} > 0 )); then
    case " $groups " in
      *" audio "*) ;;
      *) RTCHECK_PROBLEMS+=("user $user is not in the group audio")
         RTCHECK_FIX+=("sudo usermod -aG audio $user") ;;
    esac
    if [[ ! -f "$limits_file" ]]; then
      RTCHECK_PROBLEMS+=("$limits_file is missing")
      RTCHECK_FIX+=("sudo dpkg-reconfigure sonora   (or: sudo ./install.sh)")
    fi
    # The limits come from the file through PAM at login, so after any fix
    # the session must be new.
    RTCHECK_FIX+=("then log out and back in (or reboot) so the limits take effect")
  fi
  (( ${#RTCHECK_PROBLEMS[@]} == 0 ))
}

# The memlock part alone: the dev launcher falls back to --no-memlock on it.
rtcheck_memlock_ok() { [[ "$(rtcheck_probe memlock)" == unlimited ]]; }

rtcheck_message() {
  local p f
  echo "Sonora cannot record reliably on this session:"
  for p in "${RTCHECK_PROBLEMS[@]}"; do echo "  - $p"; done
  echo "Fix:"
  for f in "${RTCHECK_FIX[@]}"; do echo "  $f"; done
  echo "Or start with --no-memlock to try the DAW anyway (not for recording)."
}

# A held notice for a launch from a menu with no terminal.
rtcheck_notify() {
  [[ -t 2 ]] && return 0
  local text="$1"
  if command -v notify-send >/dev/null; then
    notify-send -u critical "Sonora" "$text" || true
  elif command -v zenity >/dev/null; then
    zenity --error --no-markup --text="$text" || true
  elif command -v kdialog >/dev/null; then
    kdialog --error "$text" || true
  fi
}

# rtcheck_enforce strict|warn
#   strict: any problem refuses (returns 1) after printing the fix.
#   warn:   prints the same text and returns 0 (dev use).
rtcheck_enforce() {
  local mode="$1" text
  rtcheck_scan && return 0
  text="$(rtcheck_message)"
  echo "$text" >&2
  if [[ "$mode" == strict ]]; then
    rtcheck_notify "$text"
    return 1
  fi
  return 0
}
