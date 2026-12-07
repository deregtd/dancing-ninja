#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 2 ]]; then
    printf 'Usage: %s APP_BUNDLE OUTPUT_ZIP\n' "$0" >&2
    exit 2
fi

app="$1"
output="$2"
identity="${MACOS_SIGNING_IDENTITY:?Set MACOS_SIGNING_IDENTITY to the Developer ID Application identity}"
team="${APPLE_TEAM_ID:?Set APPLE_TEAM_ID to the signing team}"
test -x "$app/Contents/MacOS/dancing-ninja"
test -d "$app/Contents/Frameworks"
test "$(plutil -extract CFBundleIdentifier raw "$app/Contents/Info.plist")" = ninja.dancing.game

sign=(codesign --force --sign "$identity" --timestamp --options runtime)
if [[ -n "${MACOS_SIGNING_KEYCHAIN:-}" ]]; then
    sign+=(--keychain "$MACOS_SIGNING_KEYCHAIN")
fi

if [[ -n "${APPLE_NOTARY_PROFILE:-}" ]]; then
    auth=(--keychain-profile "$APPLE_NOTARY_PROFILE")
else
    auth=(
        --key "${APP_STORE_CONNECT_API_PRIVATE_KEY_PATH:?Set the notarization private key path}"
        --key-id "${APP_STORE_CONNECT_API_KEY_ID:?Set the notarization key ID}"
        --issuer "${APP_STORE_CONNECT_API_ISSUER_ID:?Set the notarization issuer ID}"
    )
fi

work="$(mktemp -d "${TMPDIR:-/tmp}/dancing-ninja-notary.XXXXXX")"
trap 'rm -rf -- "$work"' EXIT

find "$app/Contents/Frameworks" -type f -name '*.dylib' -print0 > "$work/libraries"
test -s "$work/libraries"
while IFS= read -r -d '' library; do
    "${sign[@]}" "$library"
done < "$work/libraries"
"${sign[@]}" "$app"
codesign --verify --deep --strict "$app"
signature="$(codesign --display --verbose=4 "$app" 2>&1)"
printf '%s\n' "$signature" | grep '^Authority=Developer ID Application:'
printf '%s\n' "$signature" | grep -Fx "TeamIdentifier=$team"
"$app/Contents/MacOS/dancing-ninja" --help >/dev/null

ditto -c -k --keepParent "$app" "$work/submission.zip"
submit_status=0
xcrun notarytool submit "$work/submission.zip" "${auth[@]}" --wait --timeout 45m \
    --output-format json > "$work/submission.json" || submit_status=$?
submission_id="$(plutil -extract id raw "$work/submission.json" 2>/dev/null || true)"
result="$(plutil -extract status raw "$work/submission.json" 2>/dev/null || true)"
printf 'Apple notarization %s: %s\n' "${submission_id:-no submission ID}" "${result:-no status}"
if [[ "$submit_status" != 0 || "$result" != Accepted ]]; then
    if [[ -n "$submission_id" ]]; then
        xcrun notarytool log "$submission_id" "${auth[@]}" >&2 || true
    fi
    exit 1
fi

xcrun stapler staple "$app"
ditto -c -k --keepParent "$app" "$work/release.zip"
ditto -x -k "$work/release.zip" "$work/verification"
packaged_app="$work/verification/$(basename "$app")"
codesign --verify --deep --strict "$packaged_app"
xcrun stapler validate "$packaged_app"
spctl --assess --type execute --verbose=2 "$packaged_app"
mkdir -p "$(dirname "$output")"
mv -f "$work/release.zip" "$output"
