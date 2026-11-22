#!/usr/bin/env bash
# Writes an update manifest for a release (ADR-0344, schema 1) and, given
# the key, signs it: the tree to upload as <base>/<channel>/manifest.json
# and manifest.json.sig. Any static https host serves it; the manifest pins
# each package by size and SHA-256, so the packages may live elsewhere.
# Upload is the owner's step (rsync, the host's CLI): this only stages.
#
#   tools/publish-update-manifest.sh --out DIR --version 1.3.0 \
#       --deb FILE --deb-url https://.../sonora_1.3.0_amd64.deb \
#       [--channel stable] [--build-id ID] [--notes-url URL] \
#       [--min-supported 1.0.0] [--revoked 1.2.1,1.2.2] \
#       [--issued AAAA-MM-DD] [--days 90] [--image-version V] \
#       [--key KEY.pem [--expect-pub HEX]]
set -euo pipefail

die() { echo "publish-update-manifest: $*" >&2; exit 1; }

out="" version="" deb="" deb_url="" channel=stable build_id="" notes_url=""
min_supported="" revoked="" issued="" days=90 image_version="" key="" expect=""
while [[ $# -gt 0 ]]; do
    case $1 in
        --out) out=$2 ;;
        --version) version=$2 ;;
        --deb) deb=$2 ;;
        --deb-url) deb_url=$2 ;;
        --channel) channel=$2 ;;
        --build-id) build_id=$2 ;;
        --notes-url) notes_url=$2 ;;
        --min-supported) min_supported=$2 ;;
        --revoked) revoked=$2 ;;
        --issued) issued=$2 ;;
        --days) days=$2 ;;
        --image-version) image_version=$2 ;;
        --key) key=$2 ;;
        --expect-pub) expect=$2 ;;
        *) die "unknown option $1" ;;
    esac
    shift 2
done

semver='^[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.-]+)?$'
[[ -n $out ]] || die "--out is required"
[[ $version =~ $semver ]] || die "--version must be MAJOR.MINOR.PATCH[-pre]"
[[ -z $min_supported || $min_supported =~ $semver ]] || die "--min-supported is not a version"
[[ $channel =~ ^[a-z0-9-]+$ ]] || die "--channel must be lower-case letters, digits or '-'"
[[ $days =~ ^[0-9]+$ ]] || die "--days must be a number"
[[ -z $notes_url || $notes_url == https://* ]] || die "--notes-url must be https"
if [[ -n $deb ]]; then
    [[ -f $deb ]] || die "no package at $deb"
    [[ $deb_url == https://* ]] || die "--deb-url must be https"
fi
# Text that goes into JSON strings: no quote, backslash or control character.
for v in "$build_id" "$notes_url" "$deb_url" "$image_version"; do
    [[ $v != *[\"\\]* && $v != *[[:cntrl:]]* ]] || die "a value holds a quote, backslash or control character"
done

[[ -n $issued ]] || issued=$(date -u +%F)
expires=$(date -u -d "$issued + $days days" +%F)

revoked_json=""
if [[ -n $revoked ]]; then
    IFS=, read -r -a list <<<"$revoked"
    for r in "${list[@]}"; do
        [[ $r =~ $semver ]] || die "revoked '$r' is not a version"
        revoked_json+="${revoked_json:+,}\"$r\""
    done
fi

artifacts=""
if [[ -n $deb ]]; then
    sha=$(sha256sum "$deb" | cut -d' ' -f1)
    size=$(wc -c <"$deb" | tr -d ' ')
    artifacts+="{\"kind\":\"deb\",\"arch\":\"amd64\",\"url\":\"$deb_url\",\"sha256\":\"$sha\",\"size\":$size}"
fi
if [[ -n $image_version ]]; then
    artifacts+="${artifacts:+,}{\"kind\":\"image-bundle\",\"note\":\"use sonora-update\",\"version\":\"$image_version\"}"
fi

latest="\"version\":\"$version\""
[[ -z $build_id ]] || latest+=",\"build_id\":\"$build_id\""
[[ -z $notes_url ]] || latest+=",\"notes_url\":\"$notes_url\""
[[ -z $min_supported ]] || latest+=",\"min_supported\":\"$min_supported\""

dir="$out/$channel"
mkdir -p "$dir"
printf '{"schema":1,"product":"sonora","channel":"%s","issued":"%s","expires":"%s","latest":{%s},"revoked":[%s],"artifacts":[%s]}\n' \
    "$channel" "$issued" "$expires" "$latest" "$revoked_json" "$artifacts" >"$dir/manifest.json"
echo "wrote $dir/manifest.json (expires $expires)"

if [[ -n $key ]]; then
    if [[ -n $expect ]]; then
        "$(dirname "$0")/sign-manifest.sh" "$key" "$dir/manifest.json" --expect-pub "$expect"
    else
        "$(dirname "$0")/sign-manifest.sh" "$key" "$dir/manifest.json"
    fi
    echo "upload $dir/manifest.json and manifest.json.sig to <base>/$channel/"
else
    echo "not signed: run tools/sign-manifest.sh KEY $dir/manifest.json on the machine with the key"
fi
