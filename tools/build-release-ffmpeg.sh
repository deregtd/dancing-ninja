#!/usr/bin/env bash
set -euo pipefail

mode="${1:?Pass source or build}"
work="${2:?Pass a work directory}"
jobs="${3:-2}"
version=9.1
checksum=1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433
archive="ffmpeg-$version.tar.xz"
script_dir=$(cd -- "$(dirname -- "$0")" && pwd)
mkdir -p -- "$work"
cd -- "$work"
work=$(pwd)

verify_source() {
    local actual
    actual=$(cmake -E sha256sum "$archive")
    if [[ ${actual%% *} != "$checksum" ]]; then
        printf 'Unexpected SHA-256 for %s\n' "$archive" >&2
        exit 1
    fi
}

case "$mode" in
    source)
        if [[ ! -f "$archive" ]]; then
            curl -fsSL --retry 3 "https://ffmpeg.org/releases/$archive" -o "$archive.download"
            mv -- "$archive.download" "$archive"
        fi
        verify_source
        tar -cJf ffmpeg-source.tar.xz "$archive" -C "$script_dir" build-release-ffmpeg.sh
        exit 0
        ;;
    build)
        tar -xJf ffmpeg-source.tar.xz "$archive"
        verify_source
        ;;
    *)
        printf 'Usage: %s source|build WORK_DIR [JOBS]\n' "$0" >&2
        exit 2
        ;;
esac

tar -xJf "$archive"
prefix="$work/install"
set --
case "$(uname -s)" in
    MINGW*|MSYS*|UCRT*)
        prefix=$(cygpath -m "$prefix")
        set -- --target-os=mingw32
        ;;
esac

mkdir -p ffmpeg-build notices/FFmpeg
(
    cd ffmpeg-build
    # Keep native decoders and audio filters. PNG artwork requires zlib.
    "../ffmpeg-$version/configure" --prefix="$prefix" "$@" \
        --enable-shared --disable-static --disable-autodetect --enable-zlib \
        --disable-gpl --disable-nonfree --disable-version3 \
        --disable-programs --disable-doc --disable-network --disable-avdevice \
        --disable-encoders --disable-muxers --disable-debug
    make -j "$jobs"
    make install
)

cp -- "ffmpeg-$version/COPYING.LGPLv2.1" "ffmpeg-$version/LICENSE.md" \
    "ffmpeg-$version/CREDITS" notices/FFmpeg/
cat > notices/FFmpeg/README.txt <<EOF
Dancing Ninja uses FFmpeg $version under the GNU Lesser General Public License
version 2.1 or later. See COPYING.LGPLv2.1 for the license text.

The corresponding FFmpeg source and build recipe are available as
ffmpeg-source.tar.xz next to the game downloads on the same GitHub release.

FFmpeg is a trademark of Fabrice Bellard.
EOF
