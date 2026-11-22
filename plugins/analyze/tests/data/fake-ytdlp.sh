#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
#
# FakeYtdlp (ADR-0350): stands in for the user's downloader in tests, pointed
# at by SONORA_YTDLP. Never touches the network. FAKE_YTDLP_MODE picks:
#   ok        progress lines, then a tiny WAV at the -o template's ref.wav
#   fail      stderr error, exit 1
#   private   the "Private video" error, exit 1
#   hang      ignores SIGTERM and keeps a child alive (proves SIGKILL to the group)
#   spam      a very large stdout (proves the reader's buffer limit)
#   argv-echo writes each argument on its own line to FAKE_YTDLP_ARGV_FILE
# `--version` always prints FAKE_YTDLP_VERSION (default 2025.01.01).
set -u

if [ "${1:-}" = "--version" ]; then
    echo "${FAKE_YTDLP_VERSION:-2025.01.01}"
    exit 0
fi

out_template=""
prev=""
for arg in "$@"; do
    if [ "$prev" = "-o" ]; then out_template=$arg; fi
    prev=$arg
done

case "${FAKE_YTDLP_MODE:-ok}" in
ok)
    for p in 0.0 25.0 50.0 75.0 100.0; do
        echo "[download] ${p}% of 1.00MiB at 1.00MiB/s ETA 00:00"
    done
    echo "[ExtractAudio] Destination: ref.wav"
    out_dir=$(dirname "$out_template")
    # 44-byte header of a 48 kHz mono 16-bit WAV with 4 silent samples.
    printf 'RIFF\054\000\000\000WAVEfmt \020\000\000\000\001\000\001\000\200\273\000\000\000\167\001\000\002\000\020\000data\010\000\000\000\000\000\000\000\000\000\000\000' \
        >"$out_dir/ref.wav"
    exit 0
    ;;
fail)
    echo "ERROR: unable to download" >&2
    exit 1
    ;;
private)
    echo "ERROR: [youtube] aaaaaaaaaaa: Private video. Sign in if you've been granted access" >&2
    exit 1
    ;;
hang)
    trap '' TERM
    sh -c 'trap "" TERM; while :; do sleep 1; done' &
    while :; do sleep 1; done
    ;;
spam)
    i=0
    while [ $i -lt 200000 ]; do
        echo "[download] spam line $i padding padding padding padding padding"
        i=$((i + 1))
    done
    exit 0
    ;;
argv-echo)
    : >"${FAKE_YTDLP_ARGV_FILE:?FAKE_YTDLP_ARGV_FILE not set}"
    for arg in "$@"; do printf '%s\n' "$arg" >>"$FAKE_YTDLP_ARGV_FILE"; done
    exit 0
    ;;
*)
    echo "fake-ytdlp: unknown mode" >&2
    exit 2
    ;;
esac
