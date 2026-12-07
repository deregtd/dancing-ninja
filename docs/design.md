# Product design

## What Dancing Ninja should do well

At a cabinet, a dancer should be able to take over a pad, find a song at an appropriate level, and play it without reaching for a keyboard. At home, a dancer should be able to find the part that tripped them up and practice it. The same local installation should work with a folder of existing StepMania packs and without an account or network connection.

Use original menus, graphics, sounds, and teaching charts. Treat existing four-panel games as references for gameplay and compatibility. [ITGmania](https://github.com/itgmania/itgmania) is a useful open-source reference for pack behavior and chart analysis. The design will use it as a comparison implementation. Revisit that decision if the cabinet prototype shows that a fresh runtime costs more than the product differences justify.

## Play styles and scoring

| Style | Pads | Chart and player assignment |
| --- | --- | --- |
| Singles | One pad per player | A four-lane chart. One dancer can play alone, or two can each choose a Singles chart for the same song and compatible soundtrack. |
| Doubles | Two pads, one dancer | One eight-lane chart and one result. Assign both pads to the same player. |
| Couples | Two pads, two dancers | One authored eight-lane chart with distinct four-lane parts for the two dancers. Keep individual results and show them side by side. |

Model players, pads, note lanes, and chart parts separately in the first build. Couples and two-player Singles can share a two-field display while keeping their own chart-selection behavior. Use [StepMania’s play-style definitions](https://github.com/stepmania/stepmania/wiki/Supported-Game-Modes) and check Couples fixtures against real eight-lane files.

Start with one versioned scoring ruleset and visible early/late feedback. Store the ruleset with every result so timing-window changes do not change the meaning of old scores. Make practice results identifiable and keep them out of ordinary personal bests.

## Song discovery

Open song select on the cabinet in a short, predictable view with the current player names, pad assignments, and chart levels visible. Make search, packs, favorites, recent songs, and filtered browsing first-class views, and provide a song preview when focused. Restore the last view for the session. Offer a random choice within the current filters so a party can get moving.

- **Song.** Title, artist, pack, artwork, tempo, and optional genre describe the recording and its library entries. Each dancer can mark the recording as a favorite, liked, neutral, or disliked. Read genre from pack metadata when present. Keep unknown genres visible and allow local tags.
- **Chart.** Style, author, source level, and pattern tags belong to the chart. Keep pack ratings and their scale context visible. Show chart availability and a useful range of levels across a song’s charts before it is selected.
- **Dancer.** Let each dancer optionally mark a played chart as easy, about right, or hard for the listed rating. Keep that feedback separate from the song like, scored performance, and any estimated difficulty. Put the two quick actions on the results screen with a clear path to skip them.

Useful chart filters include style, level range, gallops, syncopation, freezes (holds), jumps, and crossovers. A filter can also request the absence of a pattern, for example a beginner chart with no freezes. Distinguish unknown tags from measured absence. For two players, a results list should show songs with an eligible chart for each dancer when both have active level filters. Debounce preview changes so browsing never stalls waiting on media.

## Passing the pad

The cabinet opens on a **Hit Start** splash screen. Each pad opens its own dancer picker with **Start**. The first dancer to confirm opens Home. Arcade and Practice carry the selected dancers into song select. Start descends from browse type to group to song, and Select goes back while preserving the selection. On the song row, Up and Down choose a chart in the shared list. The left and right noteskin arrows track the selected charts, and each active pad has a stats panel for its part. The browser favors the last deliberate game type and finds each pad's nearest available meter without changing its target. Start confirms in place. A Couples chart is shared, so a chart change clears both confirmations.

Hold Select in song select to change the originating pad's dancer, noteskin, suggested feet, or arrow speed. The dancer picker and its name grid stay on that pad's side. Word starts capitalize automatically, and Shift changes the next letter's case. The idle pad can open a picker while a solo Singles song plays and join the remaining steps after confirming. The corner strips show each pad's status.

**Quick Play** starts at the top of the picker and uses fresh settings when selected from a saved dancer. Its settings stay in memory, and its replays are anonymous. Start a song with a snapshot of each dancer's settings and pad assignment. Keep per-pad indicators available when identical controllers need to be reassigned.

Store preferences locally per saved dancer, including scroll speed, arrow visibility modifiers, and noteskin. Machine and device settings cover input mappings, audio/display calibration, and accessibility defaults where appropriate. For a quick rotation, pin recent dancers and offer a visible **Next dancer** action on results. Explore a multi-song queue only after the immediate handoff works well.

## Learning and practice

Learning opens from Home and saves each named profile’s best grade and clears. The tree scrolls horizontally from First Steps to Expert. Lessons list the skills they build on and place those prerequisites in columns to the left. Advanced lessons also require any two Intermediate clears. Players can manually unlock an individual lesson through a two-step confirmation, and previous attempts retain access when prerequisites change. Clears still come from playing the lesson. A second profile can join the shared Singles lesson when both profiles have access to it. The tree shows each pad’s result or lock on its side of the lesson card.

Lessons use generated bass and drum grooves or authored beat ranges in song charts. Getting started leaves several beats between targets. Beginner turns spaced walks into short quarter-note combinations, then introduces eighth notes in groups. Song excerpts give dancers at least four seconds to hear the beat and read the incoming arrows. Lessons with a matching chart and recording in the player's library use that excerpt. They fall back to a generated beat drill or a bundled original arrangement and chart. The panel and hold checks have binary goals. Other lessons clear at B and mark mastery at AAA. Slowed rehearsals display feedback and full-tempo attempts save progress. Lesson results and arcade records use separate database tables.

- **Guided feet.** L/R suggestions use a chart-wide foot path with costs for travel, crossing, hold switches, and other movements. The guide omits unassigned steps. A normal dance pad detects panels, so success is judged by the panels and timing. Original drills can use manual annotations. [ITGmania footwork design](https://mjvotaw.github.io/posts/step-annotation/step-annotations/)
- **Practice a song.** The long-Start options set a shared full-song tempo from 50% to 100%. Results mark missed heads and dropped holds per dancer. The picker seeks by song time and can jump between mistakes. An excerpt gives four seconds of count-in at the playback speed and up to eight seconds of chart time at the chosen point. The first second is for listening, and a drum pulse covers any count-in before the recording starts. FFmpeg time-stretches the music while preserving pitch, and the playback clock maps output frames back to chart time at the chosen rate. Select requeues the same excerpt, and Start restores the scored review. [FFmpeg tempo filter](https://ffmpeg.org/ffmpeg-filters.html#atempo)
- **Useful feedback.** Show whether misses cluster early, late, or in a specific section. When a dancer misses two or more of the same kind of step in at least three judged opportunities and misses at least one third of them, results can suggest a practice excerpt. The practice picker starts at the lead-in for the suggested pattern. Inferred foot assignments describe the chart’s route, while the recommendation uses the dancer’s observed misses and dropped holds.
- **Readable play.** Offer a static background, strong receptor/arrow contrast, and reduced flashing. Keep scroll speed and practice playback rate independent. Let beginner profiles save the presentation settings that help them read.

Keep attempt history and small, local segment summaries early so progression and weakness suggestions have data later. Separate segment recommendations from the first release’s basic feedback. See [Chart analysis and generation](chart-analysis.md).

## Delivery sequence

| Stage | Demonstrable outcome |
| --- | --- |
| Cabinet prototype | An original click-track chart plays on a Pi 5 with timing diagnostics, a working pad, and a repeatable renderer/video stress scene. |
| First imported song | An existing pack can be scanned, one Singles chart can be played with calibrated sound, and a second launch reuses the cache. The same engine builds on Linux, macOS, and Windows. |
| Local release | Singles, two-player Singles, Doubles, and Couples are tested with real pads and packs. Song discovery, profile handoff, timing calibration, and basic practice work from the cabinet. |
| Progression and analysis | Tagged charts, drill recommendations, and a validated segment difficulty estimate grow from local evidence. Generated intermediate charts follow playtesting and model validation. |
| Project site and optional portal | Use the existing domain for downloads and docs. Explore opt-in profile sync and portable progress after local export and stable chart identity exist. |

Open decisions include the project license, scoring window values, the initial compatibility corpus, and how the radial menu performs on a real pad. Online accounts, leaderboards, and pack hosting can be considered independently. Keep play and local history available offline.
