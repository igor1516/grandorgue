#!/usr/bin/env python3
# Copyright 2006 Milan Digital Audio LLC
# Copyright 2009-2026 GrandOrgue contributors (see AUTHORS)
# License GPL-2.0 or later
# (https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).

"""Generates a synthetic, freely redistributable organ for benchmarks.

The organ has one manual with many ranks of additive-synthesis pipes spread
over several windchests, so a full tutti puts the same load on the sound
engine as a large real sample set: thousands of distinct stereo samples with
attacks, seamless loops and release tails (smpl loop and cue release marker).
Optionally it also has percussive bell ranks (one-shot samples).

The output directory gets one WAV per pipe and an ODF (synthetic.organ) that
GrandOrgue can load directly, and the GrandOrgueBench tool reads the WAVs.

Example:
  gen-synthetic-organ.py --out /tmp/synth --ranks 40 --keys 61
"""

import argparse
import math
import os
import struct
import sys

import numpy as np

# Pitch of each rank as a GrandOrgue harmonic number: 8 is 8', 4 is 16', 16 is
# 4', 24 is 2 2/3' etc. (the footage is 64 / harmonic number)
HARMONICS = [4, 8, 8, 8, 16, 16, 24, 32, 40, 48, 64, 8, 4, 16, 8, 32]
# Spectrum shapes: (name, amplitude of harmonic n as a function of n)
TIMBRES = [
    ("Principal", lambda n: 1.0 / n**1.3),
    ("Flute", lambda n: 1.0 / n**3 if n < 4 else 0.0),
    ("Gamba", lambda n: 1.0 / n**0.8),
    ("Trumpet", lambda n: 1.0 / n**0.6 * (1.3 if n % 2 else 0.8)),
]
SAMPLE_WIDTH = 2
# The drawstop grid of the console panel
DRAWSTOP_COLS = 4
DRAWSTOP_ROWS = 6
FULL_SCALE = 32767


def midi_frequency(note, harmonic):
    return 440.0 * 2 ** ((note - 69) / 12.0) * harmonic / 8.0


def fold_frequency(freq, rate):
    """Breaks back high pipes by octaves, like a mixture does"""
    while freq > rate / 6:
        freq /= 2
    return freq


def tone(freq, n_frames, rate, timbre, phase_offset):
    """An additive tone; the harmonics are limited below Nyquist"""
    t = np.arange(n_frames) / rate
    out = np.zeros(n_frames)
    for n in range(1, 24):
        if freq * n >= rate * 0.45:
            break
        amp = timbre(n)
        if amp > 0:
            out += amp * np.sin(2 * math.pi * freq * n * t + phase_offset * n)
    peak = np.max(np.abs(out)) or 1.0
    return out / peak


def wav_bytes(channels, rate, loop, cue, unity_note, pitch_cents):
    """A 16-bit WAV with an smpl chunk (one loop) and an optional cue chunk"""
    data = np.clip(np.round(channels * FULL_SCALE * 0.5), -FULL_SCALE, FULL_SCALE)
    pcm = data.astype("<i2").T.tobytes()
    n_channels = channels.shape[0]
    fmt = struct.pack(
        "<HHIIHH", 1, n_channels, rate, rate * n_channels * SAMPLE_WIDTH,
        n_channels * SAMPLE_WIDTH, 16)
    chunks = [b"fmt " + struct.pack("<I", len(fmt)) + fmt]
    chunks.append(b"data" + struct.pack("<I", len(pcm)) + pcm)
    if loop is not None:
        fraction = int(max(0.0, min(0.999, pitch_cents / 100.0)) * 0xFFFFFFFF)
        smpl = struct.pack(
            "<9I", 0, 0, int(1e9 / rate), unity_note, fraction, 0, 0, 1, 0)
        smpl += struct.pack("<6I", 0, 0, loop[0], loop[1], 0, 0)
        chunks.append(b"smpl" + struct.pack("<I", len(smpl)) + smpl)
    if cue is not None:
        cue_data = struct.pack("<I", 1) + struct.pack(
            "<II4sIII", 1, cue, b"data", 0, 0, cue)
        chunks.append(b"cue " + struct.pack("<I", len(cue_data)) + cue_data)
    body = b"WAVE" + b"".join(chunks)
    return b"RIFF" + struct.pack("<I", len(body)) + body


def make_sustained_pipe(freq, rate, args, timbre, rng):
    # The loop holds a whole number of periods, so the frequency is adjusted
    # slightly to make it seamless
    n_periods = max(1, round(freq * args.loop_ms / 1000.0))
    n_loop = max(16, round(n_periods * rate / freq))
    freq = n_periods * rate / n_loop
    n_attack = rate * args.attack_ms // 1000
    n_release = rate * args.release_ms // 1000
    n_total = n_attack + n_loop + n_release
    left = tone(freq, n_total, rate, timbre, 0.0)
    right = tone(freq, n_total, rate, timbre, rng.uniform(0.1, 0.5))
    env = np.ones(n_total)
    # A speaking transient with some wind noise, then the steady loop
    env[:n_attack] = np.linspace(0.0, 1.0, n_attack) ** 0.7
    env[n_attack + n_loop:] = np.exp(
        np.linspace(0.0, math.log(1e-3), n_release))
    noise = np.zeros(n_total)
    noise[:n_attack] = rng.normal(0, 0.03, n_attack) * np.linspace(1, 0, n_attack)
    left = left * env + noise
    right = right * env + noise
    pan = rng.uniform(-0.3, 0.3)
    channels = np.vstack([left * (1 - pan) * 0.9, right * (1 + pan) * 0.9])
    loop = (n_attack, n_attack + n_loop - 1)
    return channels, loop, n_attack + n_loop, freq


def make_bell_pipe(freq, rate, args, rng):
    n_total = rate * args.bell_ms // 1000
    t = np.arange(n_total) / rate
    # Inharmonic partials of a bell, each decaying at its own rate
    out = np.zeros(n_total)
    for ratio, amp, decay in [(0.5, 0.5, 1.2), (1.0, 1.0, 2.0), (1.19, 0.6, 3.0),
                              (1.5, 0.4, 3.5), (2.0, 0.5, 4.0), (2.74, 0.3, 6.0)]:
        if freq * ratio < rate * 0.45:
            out += amp * np.sin(2 * math.pi * freq * ratio * t) * np.exp(-decay * t)
    out /= np.max(np.abs(out)) or 1.0
    channels = np.vstack([out * 0.9, out * 0.85])
    return channels, freq


def pipe_cents(freq):
    """The unity note and the cents above it (smpl allows only a positive
    fraction of a semitone)"""
    exact = 69 + 12 * math.log2(freq / 440.0)
    unity = int(math.floor(exact))
    return (exact - unity) * 100.0, unity


def write_odf(path, args, ranks):
    lines = [
        "[Organ]",
        "ChurchName=Synthetic benchmark organ",
        "ChurchAddress=Generated by gen-synthetic-organ.py",
        "OrganBuilder=GrandOrgue fork benchmark",
        "NumberOfManuals=1",
        "HasPedals=N",
        "NumberOfGenerals=0",
        "NumberOfEnclosures=0",
        "NumberOfTremulants=0",
        "NumberOfWindchestGroups=%d" % args.windchests,
        "NumberOfReversiblePistons=0",
        "NumberOfDivisionalCouplers=0",
        "DivisionalsStoreTremulants=N",
        "DivisionalsStoreIntermanualCouplers=N",
        "DivisionalsStoreIntramanualCouplers=N",
        "GeneralsStoreDivisionalCouplers=N",
        "CombinationsStoreNonDisplayedDrawstops=Y",
        # A plain console panel, so the organ opens in the GrandOrgue GUI too
        "DispScreenSizeHoriz=%d" % args.panel_width,
        "DispScreenSizeVert=%d" % args.panel_height,
        "DispDrawstopBackgroundImageNum=1",
        "DispConsoleBackgroundImageNum=1",
        "DispKeyHorizBackgroundImageNum=1",
        "DispKeyVertBackgroundImageNum=1",
        "DispDrawstopInsetBackgroundImageNum=1",
        "DispControlLabelFont=Arial",
        "DispShortcutKeyLabelFont=Arial",
        "DispShortcutKeyLabelColour=Black",
        "DispGroupLabelFont=Arial",
        "DispDrawstopCols=%d" % DRAWSTOP_COLS,
        "DispDrawstopRows=%d" % DRAWSTOP_ROWS,
        "DispDrawstopColsOffset=N",
        "DispDrawstopOuterColOffsetUp=N",
        "DispPairDrawstopCols=N",
        "DispExtraDrawstopRows=0",
        "DispExtraDrawstopCols=0",
        "DispButtonCols=10",
        "DispExtraButtonRows=0",
        "DispExtraPedalButtonRow=N",
        "DispButtonsAboveManuals=N",
        "DispTrimAboveManuals=N",
        "DispTrimBelowManuals=N",
        "DispTrimAboveExtraRows=N",
        "DispExtraDrawstopRowsAboveExtraButtonRows=N",
        "NumberOfLabels=0",
        "",
        "[Manual001]",
        "Name=Manual",
        "Displayed=Y",
        "NumberOfLogicalKeys=%d" % args.keys,
        "FirstAccessibleKeyLogicalKeyNumber=1",
        "FirstAccessibleKeyMIDINoteNumber=%d" % args.first_note,
        "NumberOfAccessibleKeys=%d" % args.keys,
        "NumberOfStops=%d" % len(ranks),
    ]
    lines += ["Stop%03d=%03d" % (i + 1, i + 1) for i in range(len(ranks))]
    lines += ["NumberOfCouplers=0", "NumberOfDivisionals=0", ""]
    for w in range(args.windchests):
        lines += ["[WindchestGroup%03d]" % (w + 1), "Name=Windchest %d" % (w + 1),
                  "NumberOfEnclosures=0", "NumberOfTremulants=0", ""]
    for i, rank in enumerate(ranks):
        lines += [
            "[Stop%03d]" % (i + 1),
            "Name=%s" % rank["name"],
            "NumberOfLogicalPipes=%d" % args.keys,
            "NumberOfAccessiblePipes=%d" % args.keys,
            "FirstAccessiblePipeLogicalPipeNumber=1",
            "FirstAccessiblePipeLogicalKeyNumber=1",
            "WindchestGroup=%03d" % rank["windchest"],
            "Percussive=%s" % ("Y" if rank["percussive"] else "N"),
            "DefaultToEngaged=N",
            "AmplitudeLevel=100",
        ]
        # The drawstops of the first DRAWSTOP_COLS * DRAWSTOP_ROWS ranks are
        # shown on the console, column by column
        if i < DRAWSTOP_COLS * DRAWSTOP_ROWS:
            lines += ["Displayed=Y",
                      "DispDrawstopCol=%d" % (1 + i // DRAWSTOP_ROWS),
                      "DispDrawstopRow=%d" % (1 + i % DRAWSTOP_ROWS)]
        else:
            lines.append("Displayed=N")
        lines += ["Pipe%03d=%s" % (k + 1, f) for k, f in enumerate(rank["files"])]
        lines.append("")
    with open(path, "w", newline="\r\n") as odf:
        odf.write("\n".join(lines))


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", required=True, help="output directory")
    parser.add_argument("--ranks", type=int, default=40, help="sustained ranks")
    parser.add_argument("--bells", type=int, default=1, help="percussive bell ranks")
    parser.add_argument("--keys", type=int, default=61)
    parser.add_argument("--first-note", type=int, default=36)
    parser.add_argument("--windchests", type=int, default=4)
    parser.add_argument("--rate", type=int, default=48000)
    parser.add_argument("--attack-ms", type=int, default=150)
    parser.add_argument("--loop-ms", type=int, default=500)
    parser.add_argument("--release-ms", type=int, default=600)
    parser.add_argument("--bell-ms", type=int, default=3000)
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--panel-width", type=int, default=1024,
                        help="console panel width in pixels")
    parser.add_argument("--panel-height", type=int, default=600)
    args = parser.parse_args()

    rng = np.random.default_rng(args.seed)
    os.makedirs(args.out, exist_ok=True)
    ranks = []
    n_ranks = args.ranks + args.bells
    for r in range(n_ranks):
        is_bell = r >= args.ranks
        harmonic = 8 if is_bell else HARMONICS[r % len(HARMONICS)]
        timbre_name, timbre = TIMBRES[r % len(TIMBRES)]
        name = "Bells" if is_bell else "%s %s' %d" % (
            timbre_name, round(64.0 / harmonic, 2), r + 1)
        rank_dir = "R%03d" % (r + 1)
        os.makedirs(os.path.join(args.out, rank_dir), exist_ok=True)
        files = []
        for k in range(args.keys):
            note = args.first_note + k
            freq = fold_frequency(midi_frequency(note, harmonic), args.rate)
            if is_bell:
                channels, freq = make_bell_pipe(freq * 2, args.rate, args, rng)
                cents, unity = pipe_cents(freq)
                data = wav_bytes(channels, args.rate, None, None, unity, cents)
            else:
                channels, loop, cue, freq = make_sustained_pipe(
                    freq, args.rate, args, timbre, rng)
                cents, unity = pipe_cents(freq)
                data = wav_bytes(channels, args.rate, loop, cue, unity, cents)
            file_name = "%03d.wav" % note
            with open(os.path.join(args.out, rank_dir, file_name), "wb") as f:
                f.write(data)
            files.append(rank_dir + "\\" + file_name)
        ranks.append({"name": name, "files": files, "percussive": is_bell,
                      "windchest": 1 + r % args.windchests})
        sys.stdout.write("\rrank %d/%d" % (r + 1, n_ranks))
        sys.stdout.flush()
    write_odf(os.path.join(args.out, "synthetic.organ"), args, ranks)
    print("\nwritten %d pipes to %s" % (n_ranks * args.keys, args.out))


if __name__ == "__main__":
    main()
