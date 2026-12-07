# Dancing Ninja

<img src="assets/app/dancing-ninja-logo.png" alt="Dancing Ninja mascot crouching on a four-panel dance pad" width="180">

Dancing Ninja is being built as an open-source game for four-panel dance pads. The goal is responsive, offline-first play with existing StepMania song packs, quick pad handoffs between dancers, and practice for the patterns players encounter in songs.

The target clients are Linux, macOS, and Windows. Raspberry Pi 5 is the minimum hardware target for the first release. Pi 4 and lower-cost boards are candidates for a reduced-media configuration after benchmarking.

## Run the prototype

The prototype plays solo and two-player Single, Double, and Couples with taps, jumps, holds, mines, and rolls. It reads StepMania-style folders and SM or SSC simfiles, including In The Groove packs, caches normalized chart data in SQLite, and plays a background video when the song specifies a supported cue or has one local video.

Mines take life and break combo. Retap a roll at least every half second to finish it. In The Groove charts use Dancing Ninja scoring. The importer handles SSC warps and the negative BPM changes and stops used to encode warps in older SM files. Packs with an ITG sync bias can declare `SyncOffset=ITG` in the `[Group]` section of `Pack.ini`. Packs without that setting use their authored simfile offsets. [ITGmania pack sync](https://github.com/itgmania/itgmania/releases/tag/v1.0.0#packini)

Build with a C++20 compiler, CMake, Rust with Cargo (tested with 1.97.1), SDL3 3.2+, FFmpeg 5+ development libraries including libavfilter, FreeType, SQLite development files, and pkg-config. Cargo fetches the pinned footwork planner on the first build. For Windows UCRT64 builds, install the UCRT64 Rust package alongside the C++ compiler. On macOS with Homebrew, `brew install sdl3 ffmpeg freetype pkgconf` provides the native libraries alongside the system SQLite SDK. Set `CMAKE_PREFIX_PATH` to the SDL3 installation prefix if CMake needs help locating it.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/dancing-ninja "/path/to/Songs"
```

On macOS, build the locally signed app bundle with `cmake --build build --target dancing_ninja_macos_app`. Double-click `build/Dancing Ninja.app` in Finder and choose your Songs folder. The app remembers the folder for later launches. To open a specific library from Terminal, run `open -n "build/Dancing Ninja.app" --args "/path/to/Songs"`.

The [release build notes](docs/releases.md) cover platform downloads, Linux runtime packages, and the GitHub Actions workflow.

At the **Hit Start** splash screen, press **Start** on either pad to open its dancer picker. **Quick Play** is selected first. It keeps dancer settings in memory and saves replays anonymously. Choose a saved dancer or select **+ New Dancer** to save personal bests. Each pad has its own picker and name editor, so both dancers can choose at the same time. Use the grid or type the name. Each word starts with a capital, and the grid’s **Shift** changes the next letter’s case. When sharing a keyboard, press **Tab** to switch which name receives typing.

Home offers **Arcade**, **Practice**, **Learning**, **Settings**, and **Quit**. Arcade fails a player at zero life and ends the song when every player has failed. In Arcade Versus, a failed player can keep stepping while the other player is still in, with life locked at zero. Practice plays through the full song and the gauge can refill after zero. A zero at any point still earns an F.

**Learning** is a four-panel Singles skill tree from the first steps through Expert. Choose or create a saved dancer, use the arrows to select a skill, and press **Start**. The other pad can join from the tree with **Start** and a different saved dancer. Both pads play the same lesson after readying up, and their best results appear on the left and right of each skill. The selected column must be open for both dancers. Hold **Select** to change dancers. Tap **Select** to leave the tree or drop the second pad.

Use **Left/Right** to browse columns and **Up/Down** to choose any lesson in an open column. Clear every lesson in a column to open the next one automatically.

Hold **Start** on a playable lesson or its results to adjust each dancer's arrow speed. Use **Left/Right** to choose a speed and **Start** to apply it. The setting follows the dancer for that lesson until the game closes, including retries and rehearsal. **Sixteenth bursts** starts at 200% for dancers using the standard speed.

The early lessons give you several beats to find each panel before the next arrow. **Getting started** covers alternating feet, jumps, and holds. **Beginner** starts with side-to-side and forward-and-back walks, then introduces short quarter-note combinations and eighth notes.

**Quarter-note timing** in **On the beat** and **Eighth-note timing** at the bottom of **Beginner** show each dancer a live timing histogram. The bright marker shows the most recent hit. An early hit calls for stepping later, and a late hit calls for stepping earlier.

Press **Start** on a locked column to ask Dancing Ninja to let you through. Choose **I'm from another dojo**, then **I'm Ready**, to open the entire column for your dancer. Each dancer confirms separately. From there, you can keep opening columns by clearing lessons.

Clear binary lessons by meeting the displayed goal. A **B** or better clears a graded lesson, and **AAA** marks mastery. Results offer **Try again**, **Rehearse at 70%**, and **Back to lessons**. Full-tempo attempts update the dancer's best in Learning.

All lessons work with an empty library. The beat drills use a generated kick, bassline, and backbeat. Four song lessons use original charts and generated music when the library lacks the matching song or Singles chart. **Song phrasing** can use *Deep in You* Standard, **Crossover flow** can use *exotic ethnic* Expert, **Fast drills** can use *Horatio* Expert, and **Stops and tempo** can use *MAX 300* Expert. Song excerpts give you at least four seconds to find the beat and read the first steps. A countdown above the arrows shows when the first step is due. To use the built-in arrangements, launch from Terminal without a Songs path or cancel the first macOS folder picker. [Learning music](assets/lessons/README.md)

In song select, use **Left/Right** to scroll a row, **Down** or **Start** to open it, and **Up** or **Select** to go back. On the song row, hold **Left/Right** to keep scrolling through songs. Tap **Select** or press **Left+Right** together to return to the group row. **Browse by** remembers the last type and the last group you picked under each type across launches. While choosing a group, its tile shows how many songs match. Enter the song row to move the group beside **Browse by**, expand the song wheel, and show charts, grades, and artwork. Pad and dancer status appears in the bottom corners on the splash screen, at home, during song selection, and during gameplay.

Choose **Filters** in the **Browse by** wheel and press **Start**. Use **Up/Down** to move between rows and **Left/Right** to choose song speed, difficulty, or chart type. Speed uses the song’s fastest playable BPM. Difficulty and chart type must match the same chart. Choose **Apply** to show matching songs and charts in pack, artist, or title browsing. The active filters appear above **Browse by**. Reopen **Filters** to edit them, set a row to **Any** to clear it, or press **Select** to discard edits.

On the song row, each card shows the full audio duration in M:SS and the song's BPM or BPM range from the first playable note of each chart. BPM labels round to whole numbers. Ranges under 10% show only the fastest BPM. The highlighted song loops its pack-defined `#SAMPLESTART` and `#SAMPLELENGTH` clip at reduced volume. Charts without sample tags preview the first 12 seconds. Preview clips are capped at 30 seconds. The browser preloads the current song and both neighbors, including their artwork. When the artwork paths in a simfile are missing or broken, the importer looks for art named after the chart or music file.

Drop a UTF-8 `*.dancing-ninja-pointers.tsv` file into the song-library root to add songs to more packs. Give each line a destination pack name, a tab, and a source song folder relative to the root. Blank lines and lines starting with `#` are ignored. A pointer opens the same recording and charts from either pack. Pointer manifests from earlier previews still load. [DDR release pointer add-in](packs/ddr-arcade/README.md)

Difficulty appears as a large meter next to the chart's original difficulty name in smaller type. Meter colors follow the OutFox Soundwaves Standard palette. [Soundwaves palette](https://github.com/Tiny-Foxes/smtheme-soundwaves-community/blob/175c9a0dbfda8d2d873379a210a6b068f782152b/Modules/Theme.Colors.lua#L45-L50)

The chart list shows each saved dancer’s highest arcade grade for each chart. With two players, each grade appears on its pad’s side of the list. A clear ranks above a failed attempt, and the higher arcade score wins within each. Completed regular plays count. The preview graph estimates relative difficulty within the chart from note density, foot travel, technical steps, holds, and sustained effort. Peak notes per second appears beside it. The tempo at the first playable note sets the baseline for speed-change counts, timeline colors, and on-chart cues. Later changes require a shift of at least 10% from the last established tempo. Consecutive changes up to four seconds apart count as one sequence.

The song row shows the available game types and difficulties in one list. Each pad uses **Up/Down** to choose a chart, and its noteskin arrow and stats follow that choice. Browsing picks the closest available meter to each pad's last explicit choice and favors the last chosen game type when available. When the other pad presses **Start** and chooses a dancer, the same song stays highlighted and the list shows Single and Couples. In two-player Single each pad chooses its own difficulty. Double gives one dancer both pads. Couples uses one shared difficulty with distinct steps for each pad. Tap **Start** to ready up. In two-player play, a green arrow and a **Ready** panel mark your choice. Another button cancels your own ready state. A short zoom leads into gameplay after the active pad or both pads confirm. Hold **Start** before confirming to open the speed panel. Use **Left/Right** to set speed for this play and **Start** to confirm. **Select** returns to song select once you are unready.

On song select, hold **Select** to open the current pad's options. Press **Start** on the **Dancer** row to reopen the picker. **Up/Down** moves between options rows. The Noteskin pack row expands a tap, receptor, and hold preview while focused. Arrow speed and appearance settings follow saved dancers across pads. The second dancer can leave from the options menu.

The left pad defaults to **WASD**, **Space** for Start, and **Esc** for Select. The right pad defaults to **arrow keys**, **Enter** for Start, and **Backspace** for Select. Open **Settings → Controls** to edit each pad's keyboard and controller assignments. Move to a cell and press **Start**, or click a cell, then press the desired key, button, D-pad direction, or axis. Bindings save immediately. Press **F12** or click **Cancel** to stop a capture. Move down past the Select row to **Done**, then press **Start** to return. Connected controllers get automatic mappings where available. L-TEK green is **Start** and red is **Select**. The **Up+Down** pad chord also acts as Start in the menus. **F1/F2** adjust audio-output correction in 5 ms steps. Positive values account for sound reaching you later.

Open **Settings → Audio calibration** or press **F6** for the first pass. After four count-in clicks, alternate Left and Right on the clicks for 20 seconds. The game removes stray presses and saves the median offset from a consistent run. Then open **Settings → Song Sync**, choose a song and a Single difficulty in the full library, and press **Start**. Play up to 30 seconds of the opening. The histogram shows your latest ten hits, and arrow timing eases toward the median offset of your last five hits as you play. A consistent run saves the median from the full excerpt. Use your usual pad and audio route. **Select** or **Esc** cancels either pass. You can also start the first pass directly with `./build/dancing-ninja --calibrate-audio`.

**F5** cycles note palettes. **Classic Note** uses the default pack's subdivision colors. Extended Note adds distinct colors for triplet subdivisions, orange thirty-seconds, and green sixty-fourths. [Noteskin color conventions](https://2gd4.me/otoge/starlight/#color-coding)

**Note** is the default arrow pack. It uses StepMania 5.0.12's `midi-note` sprites for animated taps, receptors, hit flashes, holds, and rolls. Beacon and Chisel are also bundled. [Noteskin source and credits](assets/noteskins/Note/README.md)

For custom art, put one folder per style under `arrow-packs` in the data directory. Add `tap.png`, `receptor.png`, `hold-body.png`, and `hold-tail.png` (BMP also works). Use horizontal strips of equal square frames with an up-facing arrow and transparency for taps and receptors. Use grayscale for palette tinting. The body stretches along the hold, and the tail extends below it. An optional `fps.txt` sets frames per second (default 12). Restart to load the style, then choose it in the quick menu or with **F8**.

Arrows follow the chart's exact beat. At **100%** (StepMania **1×**), one beat of travel equals one arrow tile. At **150%** (**1.5×**), it equals one and a half tiles. At 720p, the gameplay arrows and lanes use 96-pixel tiles. Higher song BPM moves the arrows faster, and chart stops pause their movement. [StepMania arrow spacing](https://github.com/stepmania/stepmania/blob/v5.0.12/Themes/_fallback/metrics.ini#L166-L175) · [StepMania scroll calculation](https://github.com/stepmania/stepmania/blob/v5.0.12/src/ArrowEffects.cpp#L269-L301)

Hold **Start** on a song to open **Song options**. Each pad has its own arrow speed row. Scroll left past **50%** to find **Auto Slow**, **Auto Medium**, and **Auto Fast**. These target scroll speeds equivalent to **180**, **225**, or **270 BPM** at 100%. The game divides the target by the selected chart’s fastest BPM from its first playable note, then rounds to the nearest percent within 50–400%. The applied percentage appears in Song options and the chart panel. BPM changes and stops still affect arrow movement. Set a dancer’s default under **Arrow speed** in the dancer options opened by holding **Select**, or use Song options for the current song.

In Practice, press **Down** in Song options to select **Song tempo**, then use **Left/Right** to choose 50% to 100%. The tempo applies to both pads and slows the music, chart, and video together while preserving pitch. Restart keeps the chosen tempo. Saving best scores and grades requires a saved dancer and full tempo.

One full-width gameplay timeline advances with audio time, including during stops. Its colors and stall countdown follow the first chart used for the song. Tempo colors range from green at the slowest displayed BPM to amber and red at faster tempos. A range under 10% stays green. Larger changes can form smooth color ramps when several occur in the same direction in quick succession. Blue spans mark chart stops and delays. Black dividers mark color changes and the ends of each ramp. Each note field shows its own stall duration and the percentage change in scroll speed at slowdowns and speedups of at least 10%. For a ramp, the percentage covers the full change. The timeline cursor counts the last five quarter notes before a stall and shows how many quarter-note intervals remain until scroll resumes. Click the gameplay timeline to jump to that part of the song in test playback. The full timeline stays available for more jumps. **Select** replays the last jump. When test playback ends, **Start** returns to song select.

During play, each dancer's score percentage sits directly above the vertical life meter on their pad's side. The percentage reflects judgments completed so far. The meter glows when full. The current combo sits behind the moving arrows, and tap judgments appear in front. On an active pad, **Start** or **Select** opens the full-song pause menu with **Resume**, **Restart song**, and **End song**. Restart begins a fresh attempt with the same charts, dancers, and note speeds. A short zoom leads out of gameplay into results or back to song select. In a solo Single chart, press **Start** on the idle pad to open its dancer picker while the song keeps playing. Confirm a choice to join the remaining notes at the same difficulty. A mid-song entrant receives a personal result for that attempt, and best grades require the full chart.

The app saves replays to `replays.sqlite3` in its local data directory. Replays include the played chart, timing, panel presses and releases, and judgments for each dancer. Practice, lessons, interrupted runs, and test playback are labeled in the replay data.

After a song, each dancer can get a practice suggestion when they miss the same kind of step or transition more than once. **Practice missed sections** opens the suggested lead-in so the dancer can rehearse the whole movement.

Results show EX, arcade score, letter grade, max combo, judgment counts, a signed timing histogram, and a life graph. The blue You line marks the mean timing offset of that player's recorded hits. A skull marks the first drop to zero life. Numbered blocks above the life graph mark streaks of 21 or more. Hitting every arrow and completing every hold on a full chart earns **Perfect Combo**, announced at the end of the song and shown in a solid bar above that player's life graph. Either arrow axis chooses **Next song** or **Practice missed sections** in Practice results. In the section picker, tap or hold **Left/Right**, or click the timeline to pick a spot. **Up/Down** sets pitch-preserving playback speed from 50% to 100%, and **Select** returns to the review. **Start** plays a short excerpt on the full song timeline, with the rest of the song grayed out. Each excerpt starts with a four-second count-in above the arrows. During the excerpt, **Select** restarts it. **End song** from pause returns to the original review. After the excerpt, **Again** is selected by default. **Done** or **Select** returns to the review. [Scoring references and gauge settings](docs/architecture.md#scoring)

Choose **Song offset** in results to fix a recording's timing. Adjust the value with **Left/Right** or choose **Use player median** to apply the suggestion from this run. **Save** stores the adjustment for future plays across the recording's charts and pack listings. **Reset to zero** clears it when saved. Each player with timed hits contributes one median to the suggestion.

Every five seconds during play, the game logs frame rates, frame intervals, the video queue, and time spent on audio, input, update, video upload, drawing, and presentation.

To see which songs imported, pass `--list`. To run a repeatable playback, use `--song "Title" --difficulty "Beginner" --autoplay --quit-after-song`. Add `--practice` for timing guides and fail-at-end playback. For two Single difficulties, add `--mode versus --p2-difficulty "Expert"`. `DANCING_NINJA_DATA_DIR` selects a separate settings and cache directory.

The prototype handles BPM changes, offsets, stops, and delays. Unsupported note types and timing effects are listed as import warnings. Full pack compatibility, other dance styles, and an externally measured output clock are planned.

## Design

- [Product design](docs/design.md) covers play styles, song discovery, party sessions, practice, and the release sequence.
- [Runtime and pack architecture](docs/architecture.md) covers SDL3, the audio clock, input, media, and StepMania compatibility.
- [Raspberry Pi and RetroPie validation](docs/retropie.md) defines the first hardware experiment and how to install it alongside OutFox.
- [Chart analysis and generation](docs/chart-analysis.md) outlines foot placement, skill tags, difficulty estimation, and generated charts.

These are living documents. Update the relevant design when a decision changes, and record measurements with the hardware and build they came from.

The project domain is [dancing.ninja](https://dancing.ninja/).

## License

The project code is licensed under MIT. The bundled fonts and StepMania sprites include upstream notices. Release downloads use FFmpeg under LGPL 2.1 or later and include a matching source download. [MIT license](LICENSE) · [Font notices](assets/ui/) · [Noteskin notices](assets/noteskins/Note/LICENSE) · [FFmpeg source and notices](docs/releases.md#ffmpeg-source-and-licenses)
