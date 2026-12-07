# Builds and releases

Every push to `main` starts a release build. Once all platform builds, tests, and macOS notarization pass, GitHub Actions tags the pushed commit and publishes the downloads as a release with a version such as `v0.2.0`. Pull requests run the build and tests.

The version uses the largest change in the commits since the previous version tag.

| Commit | Version bump |
| --- | --- |
| A `!` before the subject colon or a `BREAKING CHANGE:` footer | Major |
| `feat:` or `feat(scope):` | Minor |
| `fix:`, maintenance commits, or any other changes | Patch |

Pushes are queued so each successful release can establish the version for the next one. A rerun reuses any version already assigned to its commit. If a newer commit has already been tagged, a delayed run for an older untagged commit skips publication. Pushing a tag in `vMAJOR.MINOR.PATCH` format also builds and publishes that version.

| Platform | Downloads |
| --- | --- |
| Linux | Debian 12-compatible x86-64 and ARM64 tar archives |
| macOS | Developer ID-signed and notarized app bundle archives for Apple silicon and Intel |
| Windows | x86-64 ZIP with required MSYS2 runtime DLLs |

The release includes SHA-256 checksums and the optional DDR pack pointer manifest. Extract the archive and supply your local StepMania or OutFox Songs directory.

On Linux, install the runtime packages below on Debian 12 or a compatible system, then run `./dancing-ninja "/path/to/Songs"` from the extracted directory.

```sh
sudo apt install zlib1g libfreetype6 libsqlite3-0 libasound2 libgl1 libudev1 libx11-6 libxcursor1 \
  libxext6 libxfixes3 libxi6 libxrandr2 libxss1 libxtst6
```

On macOS, open the extracted bundle with `open -n "Dancing Ninja.app" --args "/path/to/Songs"`. GitHub Releases include a stapled Apple notarization ticket. The `macos-build-*` workflow artifacts are ad hoc signed for development.

On Windows, run `dancing-ninja.exe "C:\path\to\Songs"` from the extracted directory in a terminal.

## FFmpeg source and licenses

All platform downloads include FFmpeg shared libraries under the GNU Lesser General Public License version 2.1 or later. The license and credits are in `notices/FFmpeg` at the Windows and Linux archive root and in `Contents/Resources/notices/FFmpeg` in the macOS app. Run the game executable with `--ffmpeg-licenses` to see the license reported by each loaded library. [FFmpeg license and source guidance](https://ffmpeg.org/legal.html)

Download `ffmpeg-source.tar.xz` from the same GitHub release for the exact upstream source tarball and [build recipe](../tools/build-release-ffmpeg.sh). The source archive is also available in the `dancing-ninja-ffmpeg-source` Actions artifact for each workflow run. Build jobs verify the upstream tarball against its pinned SHA-256 and use the same configure options on all platforms.

To use a modified FFmpeg on macOS, extract the upstream tarball, apply your changes, and use the configure, make, and install commands in the recipe with your own install prefix. The build requires Xcode Command Line Tools and NASM on Intel. From the Dancing Ninja source for the release, run the following with that prefix. The generated app is locally signed and loads FFmpeg from your chosen install directory.

```sh
export PKG_CONFIG_PATH="/path/to/modified-ffmpeg/lib/pkgconfig"
cmake -S . -B build-custom-ffmpeg -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$(brew --prefix sdl3);$(brew --prefix sqlite)"
cmake --build build-custom-ffmpeg --target dancing_ninja_macos_app
open -n "build-custom-ffmpeg/Dancing Ninja.app"
```

## macOS release signing

The release workflow signs the bundled libraries and app with Developer ID, enables hardened runtime, and obtains a secure timestamp. It submits the signed app to Apple, staples the ticket, and verifies the extracted release ZIP with Gatekeeper before GitHub publishes the release. [Apple notarization requirements](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution)

The `macos-signing` GitHub Actions environment uses the `APPLE_TEAM_ID` variable and these secrets.

| Secret | Value |
| --- | --- |
| `MACOS_DEVELOPER_ID_CERTIFICATE_P12_BASE64` | Base64-encoded PKCS#12 containing the Developer ID Application certificate and its private key |
| `MACOS_DEVELOPER_ID_CERTIFICATE_PASSWORD` | Password for the PKCS#12 |
| `APP_STORE_CONNECT_API_KEY_ID` | Notarization API key ID |
| `APP_STORE_CONNECT_API_ISSUER_ID` | App Store Connect issuer ID |
| `APP_STORE_CONNECT_API_PRIVATE_KEY` | Contents of the notarization `.p8` key |

To test signing privately before making a release, run **Build and release** from `main` with **Build and notarize private macOS test artifacts** selected. Download the two `dancing-ninja-macos-*` artifacts from the completed run.

An already bundled app can also be signed locally with a Developer ID identity and a stored `notarytool` profile.

```sh
APPLE_TEAM_ID=YOUR_TEAM_ID \
MACOS_SIGNING_IDENTITY='Developer ID Application: Your Organization (YOUR_TEAM_ID)' \
APPLE_NOTARY_PROFILE=dancing-ninja \
bash tools/sign-macos-release.sh 'build-release/Dancing Ninja.app' dist/dancing-ninja-macos.zip
```
