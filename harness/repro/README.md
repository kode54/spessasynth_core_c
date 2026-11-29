# Minimal reproducer — upstream voice recycling

Upstream's `Voice.setup()` clears a named list of fields and leaves the rest,
so a note played on a recycled voice slot inherits the previous occupant's
`tuningCents` / `tuningRatio` and the volume envelope's `attenuationCb`,
`releaseStartCb`, `releaseDuration` and `releaseStartTimeSamples`. The C port
zeroes the whole voice on acquire, so the two engines part company the first
time a slot is handed out twice.

This directory reduces that to two small files and one command.

## Contents

| file | what it is |
|---|---|
| `make_repro_midi.mjs` | writes `recycle_repro.mid` — 8 strikes of note 60, program 0, one channel, sends off |
| `strip_bank.ts` | cuts a full bank down to only what a MIDI plays, via `getUsedProgramsAndKeys` + `BasicSoundBank.trim` |
| `recycle_repro.mid` | 125 bytes, generated |
| `recycle_repro.sf2` | 3.7 MB, generated — Tyroland's preset 0:0 "Piano 1", note 60 only |

## Building it

```sh
node make_repro_midi.mjs
tsx strip_bank.ts /usr/share/soundfonts/TyrolandGS30finalfixed.sf2 \
    recycle_repro.mid recycle_repro.sf2
```

The strip is the whole of Tyroland reduced to the one instrument that triggers
the fault — 893,418,512 bytes to 3,691,278 (0.41%), 1774 presets to 1, 4056
samples to 5. Set `SPESSA_VERBOSE=1` to watch `trim` narrate the zones it drops.

Five samples rather than one because "Piano 1" layers that many zones over note
60 at velocity 100; `trim` keeps exactly the zones that sound and no others.

## Reproducing

From `harness/`:

```sh
tsx render_js.ts repro/recycle_repro.sf2 repro/recycle_repro.mid repro/stock.wav
git -C ../../spessasynth_core apply ../upstream-recycle-init.patch
tsx render_js.ts repro/recycle_repro.sf2 repro/recycle_repro.mid repro/patched.wav
./build/ss_render_c repro/recycle_repro.sf2 repro/recycle_repro.mid repro/c_port.wav

node compare.mjs repro/stock.wav   repro/patched.wav
node compare.mjs repro/patched.wav repro/c_port.wav
```

Measured 2026-08-12:

| pair | SNR | first divergence |
|---|---|---|
| stock upstream vs patched upstream | 54.16 dB | 2.5113 s |
| stock upstream vs C port | 54.15 dB | 2.5113 s |
| **patched upstream vs C port** | **106.23 dB** | none |

Patching upstream moves upstream's own render by 54 dB, and the C port lands on
the patched side at 106 dB — near-identical, worst window correlation 1.000.
So the difference is entirely this one behaviour, with nothing else left over.

## Why eight notes

The voice pool is larger than the note count for the first few strikes, so each
one gets a fresh slot and renders the same no matter what `setup()` clears.
Only once a slot is reused does the stale state get read. That threshold is
visible on the corpus `notecount` and `randompan` axes, dry:

| notes | 1 | 2 | 4 | 8 | 16 |
|---|---|---|---|---|---|
| SNR (dB) | 93.9 | 106.1 | 106.2 | 54.1 | 52.4 |

Eight is the first count that breaks, and the 2.5113 s divergence point here is
the same one both of those cells report — this file is that cell, minus the
corpus and the 893 MB bank.

## Notes

- Renders are gitignored. `recycle_repro.sf2` is too: it is one command to
  regenerate, and it carries five of Tyroland's samples verbatim, so check that
  bank's licence before attaching it to a public bug report.
- Do not leave the reference checkout patched. Every harness comparison is
  against `../../spessasynth_core`, so a stray patch silently rebases the
  corpus baseline — the C port would read ~106 dB on these axes for the wrong
  reason. Revert with
  `git -C ../../spessasynth_core apply -R ../upstream-recycle-init.patch`.
- A partial fix on the C side is worse than none: the inherited values only
  make sense alongside the slot order that produced them. Preserving the fields
  while keeping the LIFO free list measures 2.37 dB, and adding
  lowest-slot-first acquire on top does not move it. Matching upstream means
  matching its allocator too.
