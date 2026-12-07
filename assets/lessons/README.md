# Learning music

The four built-in arrangements and stepcharts are original Dancing Ninja material and use the project's [MIT license](../../LICENSE). Learning uses them when the player's library lacks the matching song or Singles chart.

| Lesson | Arrangement |
| --- | --- |
| Song phrasing | 140 BPM with a syncopated lead melody |
| Crossover flow | 140 BPM with alternating melody accents |
| Fast drills | 160 BPM with short sixteenth-note phrases |
| Stops and tempo | 140 BPM, then four beats at 105 BPM, a 900 ms stop, and a return to 140 BPM |

Each arrangement starts with eight beats of musical introduction, and the first step lands on beat 12. The music is synthesized from the tempo and stop entries in each lesson chart. To regenerate the stereo Opus files, run `python3 tools/generate-lesson-music.py` from the project root with FFmpeg and its libopus encoder installed.
