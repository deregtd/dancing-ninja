# Learning music

Learning uses the following Singles excerpts when it finds the matching chart and audio in your song library. The beat ranges were checked against the [DDR 1st–A20 Plus archive](../../packs/ddr-arcade/README.md). Lessons with no matching excerpt use a generated beat drill or one of the built-in arrangements below.

| Lesson | Song | Singles |
| --- | --- | --- |
| First song | AFTER THE GAME OF LOVE | Beginner |
| Alternate feet | Playa (Original Mix) | Beginner |
| Jumps | CUTIE CHASER(MORNING MIX) | Beginner |
| Holds | SO IN LOVE | Basic |
| Side-to-side walk | DO ME (H.I.G.E.O. MIX) | Beginner |
| Forward and back | Let the beat hit em!(CLASSIC R&B STYLE) | Beginner |
| Quarter-note combos | That's The Way (I Like It) | Basic |
| Eighth notes | DREAM A DREAM | Standard |
| Crossovers | STRICTLY BUSINESS | Basic |
| Gallops | COW GIRL | Expert |
| Syncopation | jane jana | Standard |
| Jacks | SEXY PLANET | Standard |
| Footswitches | Reach Up | Standard |
| Sixteenth bursts | Get me in your sight (AMD CANCUN MIX) | Expert |
| Song phrasing | DEEP IN YOU | Standard |
| Triplets | iFUTURELIST(DDR VERSION) | Expert |
| Crossover flow | exotic ethnic | Expert |
| Fast drills | Horatio | Expert |
| Stops and tempo | MAX 300 | Expert |
| Stamina | DROP OUT(FROM NONSTOP MEGAMIX) | Challenge |

Find the panels and the two live timing lessons use generated beats. The four built-in arrangements and stepcharts are original Dancing Ninja material under the project's [MIT license](../../LICENSE).

| Lesson | Arrangement |
| --- | --- |
| Song phrasing | 140 BPM with a syncopated lead melody |
| Crossover flow | 140 BPM with alternating melody accents |
| Fast drills | 160 BPM with short sixteenth-note phrases |
| Stops and tempo | 140 BPM, then four beats at 105 BPM, a 900 ms stop, and a return to 140 BPM |

Each arrangement starts with eight beats of musical introduction, and the first step lands on beat 12. The music is synthesized from the tempo and stop entries in each lesson chart. To regenerate the stereo Opus files, run `python3 tools/generate-lesson-music.py` from the project root with FFmpeg and its libopus encoder installed.
