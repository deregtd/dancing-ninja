#!/usr/bin/env bash
set -euo pipefail

port_home="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
export DANCING_NINJA_DATA_DIR="${DANCING_NINJA_DATA_DIR:-${DDRING_DATA_DIR:-$port_home/data}}"
export SDL_AUDIODRIVER="${SDL_AUDIODRIVER:-alsa}"
mkdir -p -- "$DANCING_NINJA_DATA_DIR"
if [[ -n ${DISPLAY:-} && -f "$DANCING_NINJA_DATA_DIR/disable-x11-vsync" ]]; then
    # Bypass Mesa's vblank wait on cabinets with stalls in X11 swap.
    export SDL_RENDER_VSYNC=0
    export vblank_mode=0
fi
exec >> "$DANCING_NINJA_DATA_DIR/last-run.log" 2>&1

printf '\n--- Dancing Ninja %s ---\n' "$(date -Is)"
if [[ -n ${DISPLAY:-} ]] && command -v xrandr >/dev/null; then
    mapfile -t displays < <(xrandr --current | awk '$2 == "connected" { print $1 }')
    if [[ ${#displays[@]} == 1 ]] && xrandr --current | grep -qE '^ +1920x1080 +.*60\.'; then
        xrandr --output "${displays[0]}" --mode 1920x1080 --rate 60 ||
            printf 'Using the existing X11 display mode\n'
    fi
fi

exec "$port_home/build/dancing-ninja" "${DANCING_NINJA_SONGS:-${DDRING_SONGS:-$HOME/outfox/Songs}}" --fullscreen "$@"
