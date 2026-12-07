# Chart analysis and generation

Use one versioned analysis pipeline for chart discovery, teaching cues, difficulty research, and eventually generation. Start with easy-to-verify features on imported charts. Early checks should work on real chart segments and small, hand-labeled examples.

## 1. Describe what is there

Read note rows in musical time and their playable timestamps. Tag subdivisions, syncopation, gallops, sustained streams, holds, and jumps. Track both counts and the beat ranges where they occur. In the library, expose confidence or coverage when support is partial. A stop, warp, or scroll gimmick can change the effort of otherwise identical rhythms, so retain both timing and visual complexity. Some useful features depend on musical meter and beat placement, others depend on elapsed seconds.

The song browser counts tap panels, simultaneous rows, hold heads, and chart stops or delays. Its first gallop estimate counts pairs of single taps one sixteenth note apart with at least an eighth note of space before and after the pair. Longer sixteenth-note runs are excluded. For Couples, each pad gets counts for its own part and the shared timing events.

For discovery, try chart tags for sustained streams, gallops, short bursts, syncopation, and charts heavy on jumps or holds. A chart can have several tags. Use repeated patterns or meaningful spans for the tags and keep the existing counts for individual occurrences. Show the tags for the highlighted chart before play. When filtering by a pattern, offer a matching chart near the dancer’s preferred difficulty. DDR’s Groove Radar is a precedent for describing charts along several separate dimensions. [Konami’s DDR Universe manual](https://www.videogamemanual.com/xbox360/Dance%20Dance%20Revolution%20Universe.pdf)

The foot guide uses RSSP’s chart-wide step-parity planner, which is tested against ITGmania’s per-row annotations. Dancing Ninja supplies normalized panel events and hold tails on an elapsed-time grid with 1 ms resolution, and uses the resolved route for coach cues and chart analysis. Authored lesson cues can override the suggested feet. Singles and Doubles use their own panel layouts, and each Couples part is analyzed independently. [ITGmania foot placement design](https://mjvotaw.github.io/posts/step-annotation/step-annotations/) · [RSSP parity tests](https://github.com/pnn64/rssp/blob/9e52485381d055f10012e59d3053e07f65b1cd06/crates/rssp/tests/note_annotations_parity.rs)

## 2. Estimate segment difficulty

The song preview estimates relative difficulty across overlapping windows. It combines local density with StepML’s ideas for measuring short bursts, sustained effort, foot and body travel, and reaching from a held panel. Crossover and hold exits add local demand. The weights are heuristics and the curve is scaled to each chart’s peak. [StepML feature extraction](https://github.com/ctrueden/stepml/blob/main/src/stepml/features/feature_extractor.py)

Use author meters as noisy labels within their source scale. Validate against blind human comparisons of short sections, and split evaluation by song and pack to avoid rating the same material used during fitting. Compare against a notes-per-second baseline, separately for Singles and Doubles. Track agreement, systematic errors by pattern, and coverage before using a rating for recommendations. Use player-rated difficulty and local missed-section summaries later to personalize suggestions with enough evidence. Make the source rating, estimated rating, and player feedback independently visible.

## 3. Generate between known charts

After the segment estimator is useful, start with a constrained adaptation of an existing harder chart. Retain beat timing and important musical accents, simplify events or replace a short phrase with a playable pattern, and preserve coherent entrances, exits, hold pairs, and foot paths. Use the easier chart as a positional and difficulty reference where versions share timing. A good intermediate chart can retain a few teachable peaks. Its flow and accents need playtesting alongside its numerical estimate.

Make the output reproducible from the source revisions, target difficulty and style, algorithm version and parameters, and a seed with stable tie-breaking. Store it as an optional, clearly labeled local chart with provenance. Keep source charts intact and verify generated output with the same timing and analysis core. Check playability, variation, musical fit, and whether players consistently rate it between the two sources. Start with Singles before tackling Doubles or Couples. Compare published work as the research matures. [Dance Dance Convolution](https://arxiv.org/abs/1703.06891)
