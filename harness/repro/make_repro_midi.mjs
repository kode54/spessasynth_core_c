#!/usr/bin/env node
/**
 * Minimal reproducer for upstream's voice-recycling bug.
 *
 * Writes recycle_repro.mid: one channel, one program, one note struck eight
 * times. Nothing else — no effects sends, no controllers beyond switching the
 * sends off, no pitch bend.
 *
 * Eight is the smallest count that shows the fault. The synth's voice pool is
 * larger than that, so the first few strikes each land on a fresh slot and
 * render identically no matter what setup() clears; only once a slot is handed
 * out a second time does the previous occupant's leftover state get read. The
 * grid corpus measures the same thing on its `notecount` and `randompan` axes,
 * where the deficit against the C port appears at exactly this count:
 *
 *     notes | 1    | 2    | 4    | 8    | 16
 *     dry   | 93.9 | 106.1| 106.2| 54.1 | 52.4   (dB)
 *
 * This file is the 8-note cell, extracted so the fault can be shown without
 * the harness, the corpus or the 893 MB bank.
 *
 *   node make_repro_midi.mjs [out.mid]
 */

import * as fs from "node:fs/promises";
import * as path from "node:path";
import { fileURLToPath } from "node:url";
import {
    TPQ,
    buildFile,
    cc,
    noteOff,
    noteOn,
    program,
    tempo
} from "../tools/midi_writer.mjs";

const CH = 0;
const NOTE = 60; // middle C
const VEL = 100;
const PROGRAM = 0; // bank 0 / preset 0 — Acoustic Grand Piano
const NOTE_COUNT = 8;

const CC_EXPRESSION = 11;
const CC_REVERB = 91;
const CC_CHORUS = 93;
const CC_DELAY = 94;

const HOLD = TPQ * 2; // two beats at 120 BPM = 1 s
const TAIL = TPQ * 2;
const STEP = HOLD / 2; // strike every half second
const GAP = TPQ / 8; // released just before the next strike

const events = [tempo(120), program(0, CH, PROGRAM)];

/* The sends are silenced so the reproducer exercises the dry path only: the
 * reverb/chorus/delay tails would otherwise smear one note into the next and
 * make it ambiguous which strike diverged. */
for (const controller of [CC_REVERB, CC_CHORUS, CC_DELAY]) {
    events.push(cc(0, CH, controller, 0));
}

let at = TPQ / 4;
for (let i = 0; i < NOTE_COUNT; i++) {
    events.push(noteOn(at, CH, NOTE, VEL));
    events.push(noteOff(at + STEP - GAP, CH, NOTE));
    at += STEP;
}
events.push(cc(at + TAIL, CH, CC_EXPRESSION, 127)); // pad the tail

const outPath = path.resolve(
    process.argv[2] ??
        path.join(path.dirname(fileURLToPath(import.meta.url)), "recycle_repro.mid")
);
await fs.writeFile(outPath, buildFile(events));
console.log(
    `${NOTE_COUNT} strikes of note ${NOTE} on program ${PROGRAM} -> ${outPath}`
);
