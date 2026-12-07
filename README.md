# Dancing Ninja

<img src="assets/app/dancing-ninja-logo.png" alt="Dancing Ninja mascot crouching on a four-panel dance pad" width="180">

Dancing Ninja is an open-source four-panel dance game for offline play with existing StepMania and OutFox song packs.

- **Learn step patterns.** Follow a built-in skill tree from first steps through Expert, with footwork suggestions, live timing feedback, and progress saved for each dancer. Lessons include their own music.
- **Practice the part you missed.** Results can spot repeated mistakes and take you straight to an excerpt. Slow down the full song or a short section with pitch-preserving audio.
- **Share a cabinet.** Each pad can choose its own dancer and Singles difficulty. A second dancer can join a solo Singles song already in progress. Profiles, personal bests, and replays stay on the machine.

## Get started

Download Dancing Ninja for Linux, macOS, or Windows. Raspberry Pi 5 is the supported cabinet target. [Downloads](https://github.com/deregtd/dancing-ninja/releases/latest) · [Platform setup](docs/releases.md)

Use your existing `Songs` folder to browse by pack, artist, or title and filter by tempo, difficulty, or chart type. You can start with an empty library and still play every lesson.

## Play modes

- **Arcade.** Play solo or two-player Singles, Doubles across both pads, or Couples with a different part for each dancer. Use a saved dancer for personal bests or Quick Play for a guest.
- **Practice.** Play the full song even if you run out of life. Review timing and misses afterward, then rehearse a selected section and return to the results.
- **Learning.** Work through progressively harder skills, from basic steps and timing to crossovers and faster patterns. Rehearse at reduced tempo before attempting a clear. Two dancers with access to the same lesson can practice it together.

For a new cabinet, use Settings to map the pads and calibrate audio. Song Sync refines the cabinet’s calibration using a chart. Use Song offset in results to adjust an individual recording. [Timing and calibration](docs/architecture.md#timing-and-calibration)

## Guides

- **Cabinet setup.** Install alongside OutFox and check pad, display, and audio behavior. [Raspberry Pi and RetroPie](docs/retropie.md)
- **Song libraries.** See which chart formats are supported and how to add optional pack listings for songs you already have. [Pack import](docs/architecture.md#pack-import) · [DDR release pointers](packs/ddr-arcade/README.md)
- **Lessons and charts.** Read about built-in lesson music, scoring, and how charts are analyzed for footwork and difficulty. [Learning music](assets/lessons/README.md) · [Scoring](docs/architecture.md#scoring) · [Chart analysis](docs/chart-analysis.md)
- **Development.** See the product decisions, runtime architecture, and release pipeline. [Product design](docs/design.md) · [Runtime architecture](docs/architecture.md#native-application) · [Release workflow](docs/releases.md#builds-and-releases)

## License

Dancing Ninja’s code is MIT-licensed. The bundled fonts and StepMania sprites include upstream notices. Release downloads use FFmpeg under LGPL 2.1 or later and include matching source. [MIT license](LICENSE) · [Third-party notices](THIRD_PARTY_LICENSES.txt) · [Font notices](assets/ui/) · [Noteskin credits](assets/noteskins/Note/README.md) · [FFmpeg source and notices](docs/releases.md#ffmpeg-source-and-licenses)

## Build from source

You’ll need a C++20 compiler, CMake, Rust with Cargo, SDL3 3.2+, FFmpeg 5+ development libraries including `libavfilter`, FreeType, SQLite development files, and `pkg-config`.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/dancing-ninja "/path/to/Songs"
```

On macOS, build the app bundle with `cmake --build build --target dancing_ninja_macos_app`. The platform build jobs show the dependencies and toolchain setup used for release builds. [Platform build jobs](.github/workflows/release.yml)
