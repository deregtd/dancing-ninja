#!/usr/bin/env python3
"""Synthesize the four built-in Learning tracks and encode them with FFmpeg."""

from array import array
from functools import cache
from math import exp, sin, tau
from pathlib import Path
from random import Random
import re
import subprocess
import sys
from tempfile import TemporaryDirectory


SAMPLE_RATE = 48_000
TRACKS = {
    "phrasing": ((45, 48, 43, 47), ((0, 12), (0.75, 19), (1.5, 24), (2.5, 15), (3.5, 19))),
    "crossover-flow": ((43, 46, 48, 45), ((0, 12), (0.5, 19), (1.5, 15), (2, 24), (3, 19))),
    "fast-drills": ((42, 45, 40, 47), ((0, 12), (0.25, 19), (0.5, 24), (0.75, 19), (2.5, 15))),
    "stops-and-tempo": ((40, 43, 45, 47), ((0, 12), (1, 19), (1.5, 15), (2, 24), (3.5, 19))),
}


def chart_clock(chart):
    tags = dict(re.findall(r"#(\w+):([^;]*);", chart.read_text(encoding="utf-8")))

    def changes(tag):
        return sorted(tuple(map(float, entry.split("="))) for entry in tags[tag].split(",") if entry.strip())

    tempos = changes("BPMS")
    stops = changes("STOPS")
    offset = float(tags["OFFSET"])

    def at(beat):
        elapsed = -offset
        for index, (start, bpm) in enumerate(tempos):
            if start >= beat:
                break
            end = tempos[index + 1][0] if index + 1 < len(tempos) else beat
            elapsed += (min(beat, end) - start) * 60 / bpm
        # A stop starts after the notes on that beat and shifts later notes.
        return elapsed + sum(length for stop_beat, length in stops if stop_beat < beat)

    measures = tags["NOTES"].split(":", 5)[-1].count(",") + 1
    return at, 4 * measures


def voice(seconds, render):
    return [render(i / SAMPLE_RATE) for i in range(round(seconds * SAMPLE_RATE))]


def percussion(seed, length, decay, body=0):
    random = Random(seed)
    smoothed = 0.0

    def sample(time):
        nonlocal smoothed
        noise = random.uniform(-1, 1)
        smoothed += 0.2 * (noise - smoothed)
        attack = min(1, time * 1000)
        sound = noise - smoothed if not body else smoothed + 0.25 * sin(tau * body * time)
        return attack * sound * exp(-decay * time)

    return voice(length, sample)


@cache
def tone(note, duration, decay, harmonic):
    frequency = 440 * 2 ** ((note - 69) / 12)

    def sample(time):
        phase = tau * frequency * time
        envelope = min(1, time * 300, (duration - time) * 100) * exp(-decay * time)
        return envelope * (sin(phase) + harmonic * sin(2 * phase) + 0.08 * sin(3 * phase))

    return voice(duration, sample)


def render_track(chart, chords, riff):
    time_at, beats = chart_clock(chart)
    frame_count = round(time_at(beats) * SAMPLE_RATE)
    pcm = array("f", [0]) * (frame_count * 2)
    kick = voice(0.28, lambda t: min(1, t * 800) * exp(-15 * t)
                 * sin(tau * (52 * t + 3 * (1 - exp(-45 * t)))))
    clap = percussion(17, 0.16, 22, 178)
    hat = percussion(33, 0.07, 62)

    def mix(beat, samples, gain, pan=0):
        start = round(time_at(beat) * SAMPLE_RATE)
        begin = max(0, -start)
        end = min(len(samples), frame_count - start)
        for i in range(begin, end):
            frame = 2 * (start + i)
            pcm[frame] += gain * samples[i] * (1 - pan)
            pcm[frame + 1] += gain * samples[i] * (1 + pan)

    for beat in range(beats):
        root = chords[(beat // 4) % len(chords)]
        mix(beat, kick, 0.60 if beat % 4 == 0 else 0.49)
        if beat >= 4 and beat % 2:
            mix(beat, clap, 0.24)
        if beat >= 4:
            mix(beat + 0.5, hat, 0.12, 0.25 if beat % 2 else -0.25)
            mix(beat + 0.5, tone(root, 0.15, 8, 0.30), 0.33)
        if beat >= 8 and beat % 4 == 0:
            for offset, interval in riff:
                mix(beat + offset, tone(root + interval + 12, 0.20, 11, 0.22), 0.23, -0.14)
                mix(beat + offset + 0.5, tone(root + interval + 12, 0.20, 11, 0.22), 0.055, 0.23)

    gain = 0.88 / max(map(abs, pcm))
    fade_frames = SAMPLE_RATE // 4
    encoded = array("h", (round(sample * gain * min(1, (frame_count - i // 2) / fade_frames) * 32767)
                          for i, sample in enumerate(pcm)))
    if sys.byteorder == "big":
        encoded.byteswap()
    return encoded.tobytes()


def main():
    lessons = Path(__file__).resolve().parents[1] / "assets" / "lessons"
    with TemporaryDirectory(dir=lessons) as directory:
        scratch = Path(directory)
        for name, (chords, riff) in TRACKS.items():
            pcm = render_track(lessons / name / "lesson.sm", chords, riff)
            subprocess.run(
                ["ffmpeg", "-v", "error", "-f", "s16le", "-ar", str(SAMPLE_RATE), "-ac", "2", "-i", "pipe:0",
                 "-c:a", "libopus", "-b:a", "96k", str(scratch / f"{name}.ogg")],
                input=pcm, check=True,
            )
        for name in TRACKS:
            (scratch / f"{name}.ogg").replace(lessons / name / "music.ogg")


if __name__ == "__main__":
    main()
