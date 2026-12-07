#!/usr/bin/env bash
set -euo pipefail

game="${1:?Pass the packaged Dancing Ninja executable}"
resources="${2:?Pass the packaged resources directory}"
test -s "$resources/notices/FFmpeg/COPYING.LGPLv2.1"
test -s "$resources/notices/FFmpeg/README.txt"

licenses=$("$game" --ffmpeg-licenses | tr -d '\r')
printf '%s\n' "$licenses"
for library in libavcodec libavfilter libavformat libavutil libswresample libswscale; do
    if ! grep -Fxq "$library LGPL version 2.1 or later" <<< "$licenses"; then
        printf 'Unexpected license for %s in the release package\n' "$library" >&2
        exit 1
    fi
done

check_dir=$(mktemp -d)
trap 'rm -rf -- "$check_dir"' EXIT
cache="$check_dir/songs.sqlite3"
case "$(uname -s)" in
    MINGW*|MSYS*|UCRT*) cache=$(cygpath -m "$cache") ;;
esac
listing=$(DANCING_NINJA_DATA_DIR="${cache%/*}" "$game" "$resources/lessons" --cache "$cache" --list)
printf '%s\n' "$listing"
grep -Fq 'warnings=0' <<< "$listing"
grep -Fq 'Melodic EDM (Phrasing)' <<< "$listing"
