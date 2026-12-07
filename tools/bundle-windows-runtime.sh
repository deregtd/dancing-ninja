#!/usr/bin/env bash
set -euo pipefail

stage="${1:?Pass the installed game directory}"
runtime="${2:?Pass the UCRT64 bin directory}"
system="$(cygpath -u "${WINDIR:?}")/System32"
test -f "$stage/dancing-ninja.exe"

declare -A seen=()
queue=("$stage/dancing-ninja.exe")
for ((current = 0; current < ${#queue[@]}; ++current)); do
    imports=$(objdump -p "${queue[current]}" | awk '$1 == "DLL" && $2 == "Name:" { sub(/\r$/, "", $3); print $3 }')
    while IFS= read -r dll; do
        [[ -n "$dll" ]] || continue
        key="${dll,,}"
        [[ -z "${seen[$key]:-}" ]] || continue
        seen[$key]=1

        if [[ -f "$stage/$dll" ]]; then
            queue+=("$stage/$dll")
        elif [[ -f "$runtime/$dll" ]]; then
            cp "$runtime/$dll" "$stage/$dll"
            queue+=("$stage/$dll")
        elif [[ ! -f "$system/$dll" && "$key" != api-ms-win-* && "$key" != ext-ms-win-* ]]; then
            printf 'Missing dependency %s imported by %s\n' "$dll" "${queue[current]}" >&2
            exit 1
        fi
    done <<< "$imports"
done
