#!/bin/sh
# Stands in for `sonora-analyze reference-fx <wav> --out F [--roles R]` in
# agent_refx_process: the reference file's first word says what to do.
set -u
[ "$1" = "reference-fx" ] || exit 2
ref=$2
shift 2
out=""
roles=""
while [ $# -gt 0 ]; do
    case "$1" in
        --out) out=$2; shift 2 ;;
        --roles) roles=$2; shift 2 ;;
        *) exit 2 ;;
    esac
done
mode=$(head -n 1 "$ref")
echo "sonora-analyze: $ref: progress" >&2
case "$mode" in
    ok)
        printf '{"format":"sonora.refx/1","reference":{"sha256":"%s"},"unreached":["roles=%s"]}\n' \
            "$(printf 'a%.0s' $(seq 64))" "$roles" > "$out"
        exit 0 ;;
    fail) echo "sonora-analyze: $ref: cannot open" >&2; exit 1 ;;
    silent) exit 0 ;;
    hang) exec sleep 600 ;;
    *) exit 1 ;;
esac
