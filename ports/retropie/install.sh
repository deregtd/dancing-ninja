#!/usr/bin/env bash
set -euo pipefail

port_home="${1:-$HOME/dancing-ninja}"
port_home="$(cd -- "$port_home" && pwd)"
case "$port_home" in
    *[!a-zA-Z0-9_./-]*) printf 'Use a simple installation directory\n' >&2; exit 1 ;;
esac

frontend_ports="${RETROPIE_PORTS_DIR:-$HOME/RetroPie/roms/ports}"
port_configs="${RETROPIE_CONFIGS_DIR:-/opt/retropie/configs/ports}"
runcommand=/opt/retropie/supplementary/runcommand/runcommand.sh
[[ -x "$port_home/build/dancing-ninja" && -x "$runcommand" ]]

install -m 755 "$(dirname -- "${BASH_SOURCE[0]}")/launch.sh" "$port_home/launch.sh"
mkdir -p -- "$frontend_ports" "$port_configs/dancing-ninja"
{
    printf 'dancing-ninja-local = "XINIT-WM:%s/launch.sh"\n' "$port_home"
    printf 'default = "dancing-ninja-local"\n'
} > "$port_configs/dancing-ninja/emulators.cfg"
{
    printf '#!/usr/bin/env bash\n'
    printf 'exec "%s" 0 _PORT_ dancing-ninja ""\n' "$runcommand"
} > "$frontend_ports/Dancing Ninja.sh"
chmod 755 "$frontend_ports/Dancing Ninja.sh"
printf 'Registered %s\n' "$frontend_ports/Dancing Ninja.sh"
