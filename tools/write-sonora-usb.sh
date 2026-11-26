#!/usr/bin/env bash
# Writes ~/sonora-iso/sonora-stick.img (ISO + persistence partition, made by
# tools/make-stick-image.sh) to a USB stick. THIS ERASES THE DEVICE.
# Usage: ~/write-sonora-usb.sh [/dev/sdX]   (default: /dev/sda)
set -euo pipefail
DEV="${1:-/dev/sda}"
IMG="$HOME/sonora-iso/sonora-stick.img"

die() { echo "error: $*" >&2; exit 1; }
[[ -f "$IMG" ]] || die "$IMG not found; run tools/make-stick-image.sh."
[[ -b "$DEV" ]] || die "$DEV is not a block device."
[[ "$(lsblk -dno TYPE "$DEV")" == disk ]] || die "$DEV is not a whole disk (pass /dev/sdX, not a partition)."
[[ "$(lsblk -dno TRAN "$DEV")" == usb ]] || die "$DEV is not a USB device; refusing to write."
[[ "$(lsblk -dno RM "$DEV")" == 1 ]] || die "$DEV is not removable; refusing to write."

img_bytes=$(stat -Lc%s "$IMG"); dev_bytes=$(lsblk -bdno SIZE "$DEV")
(( dev_bytes >= img_bytes )) || die "$DEV is $((dev_bytes/1048576)) MiB; the image needs $((img_bytes/1048576)) MiB."
(( dev_bytes <= 256*1024*1024*1024 )) || die "$DEV is over 256 GiB; it looks like a backup drive."

(cd "$(dirname "$IMG")" && sha256sum -c --quiet sonora-stick.img.sha256) || die "image checksum does not match."

lsblk -o NAME,SIZE,TRAN,MODEL,FSTYPE,LABEL "$DEV"
echo
echo "EVERYTHING on $DEV will be erased and replaced by Sonora."
read -r -p "Type ERASE to continue: " reply
[[ "$reply" == ERASE ]] || die "cancelled."

for p in $(lsblk -nlo PATH "$DEV"); do
    udisksctl unmount -b "$p" >/dev/null 2>&1 || true
done
[[ -z "$(lsblk -nlo MOUNTPOINT "$DEV" | tr -d '[:space:]')" ]] || die "$DEV is still mounted; unmount it and run again."

sudo dd if="$IMG" of="$DEV" bs=4M conv=fsync status=progress
sync
sudo partprobe "$DEV" 2>/dev/null || true
echo; lsblk -o NAME,SIZE,FSTYPE,LABEL "$DEV"
echo "Done. You can remove the stick and boot from it."
