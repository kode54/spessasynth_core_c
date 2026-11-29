#!/usr/bin/env node
/**
 * GS Humanizer reproducer: Humanizer (01 03).
 *
 * Each file moves one parameter, or removes one of the gains around one
 * block, so a difference between two renders — or between the two engines —
 * points at one mechanism.  The predictions below are what the md5 groups
 * must show; they hold on the C side alone, and the same files run through
 * both engines measure the same mechanisms against upstream.
 *
 *   - the parameter limits reject a write instead of clamping it: the drive
 *     switch takes only 0-1 and the vowel only 0-4, so a 127 on the switch
 *     and a 5 on the vowel are refused and the render stays at the defaults
 *     (hz_sw_rej, hz_v5); writing 0 then 127 to the switch leaves the 0
 *     standing (hz_sw0_then_rej renders as hz_sw0);
 *   - what the program already has is the bare render: drive 0x30, switch 1,
 *     vowel a, accel 0x7f, EQ 0x40 / 0x40, pan 0x40, level 0x7f, and each
 *     written back keeps the bare render (hz_d48, hz_sw1, hz_v0, hz_a127,
 *     hz_lg64, hz_hg64, hz_pan64, hz_lev127);
 *   - the drive counts 0 as 1 (hz_d0 and hz_d1 are one render), and every
 *     other drive step sounds different;
 *   - the drive switch selects between the drive and a dry DC blocker, and
 *     both paths run every sample (the switch does not click): switch 0
 *     sounds different from the default 1, and under switch 0 the drive
 *     column is inaudible (hz_sw0_d127 renders as hz_sw0);
 *   - the five vowels (a, i, u, e, o) all sound different;
 *   - the accel column only sets the vowel crossfade's rate, so with no
 *     vowel change it is inaudible (hz_a0 renders as the bare render); with
 *     a vowel written before the notes it moves the crossfade into the
 *     music: vowel 2 with accel 0 (8.19 s), 64 (0.9 s) and the default 127
 *     (32 ms, which completes before the notes: hz_v2_a127 is hz_v2) are
 *     three different renders; a vowel changed mid-phrase dips through the
 *     halfway point, where the two banks subtract (hz_vfade);
 *   - the shelf gains clamp at plus and minus 12 dB: low gain 0 and 1 are
 *     one render, high gain 113 and 127 are one;
 *   - the output level gates everything after it: level 0 renders digital
 *     silence, and nothing under it is audible (hz_lev0_pan127 renders as
 *     hz_lev0);
 *   - the EFX control sources, on the otherwise unused CCs 21 and 22:
 *     source 1 moves the vowel up to 4 vowels up at the top of the range
 *     (hz_vowel_on is not hz_vowel_off, which is the bare render), but at
 *     vowel a a downward depth cannot move it (hz_vowel_neg_on is the bare
 *     render) and at vowel o no source can move it up (hz_vowel_top_on and
 *     hz_vowel_top_off are the bare vowel 4); source 2 moves the level,
 *     which at its top of 127 cannot move up (hz_level_top_on is the bare
 *     render) but sweeps to silence at depth 1 (hz_level_neg_on).
 *
 *   node make_efx_humanizer_repro.mjs [outdir]
 */

import * as fs from "node:fs/promises";
import * as path from "node:path";
import { fileURLToPath } from "node:url";
import {
    TPQ,
    buildFile,
    cc,
    gs,
    noteOff,
    noteOn,
    program,
    tempo
} from "../tools/midi_writer.mjs";

const CH = 0;
const PART = 0x41; // tone-map part 1 -> MIDI channel 0
const EFX = 0x03; // DT1 a2: the EFX parameter group

const gsModeOn = (tick) => gs(tick, 0x40, 0x00, 0x7f, [0]);
const efxType = (tick, type) => gs(tick, 0x40, EFX, 0x00, [(type >> 8) & 0x7f, type & 0x7f]);
const efxAssign = (tick) => gs(tick, 0x40, PART, 0x22, [1]);
/** EFX parameter number 1 is DT1 a3 03, so index 0 of the parameter list. */
const efxParam = (tick, index, value) => gs(tick, 0x40, EFX, index + 3, [value]);
const efxControlSource = (tick, which, source) => gs(tick, 0x40, EFX, 0x1b + (which - 1) * 2, [source]);
const efxControlDepth = (tick, which, depth) => gs(tick, 0x40, EFX, 0x1c + (which - 1) * 2, [depth]);

/** A sawtooth-ish chord: the formants need harmonics to hear which vowel is
 *  loaded, and the crossfade needs a sustained tone to hear its dip. */
function phrase(startTick = TPQ) {
    const events = [];
    for (const [index, note] of [45, 52, 57, 64, 69, 76].entries()) {
        const at = startTick + index * (TPQ / 4);
        events.push(noteOn(at, CH, note, 110));
        events.push(noteOff(at + TPQ * 8, CH, note));
    }
    return events;
}

function ramp(controller, ticks, from, to, steps = 16) {
    const events = [];
    for (let i = 0; i <= steps; i++) {
        const at = ticks + (i * TPQ * 8) / steps;
        events.push(cc(at, CH, controller, Math.round(from + ((to - from) * i) / steps)));
    }
    return events;
}

const HZ = 0x0103;
const THRU = 0x0000;

// Humanizer (DT1 a3 = index + 3): 1 drive, 2 drive switch, 3 vowel,
// 4 accel, 17 low gain, 18 high gain, 19 pan, 20 level.
const H_DRIVE = 0;
const H_SW = 1;
const H_V = 2;
const H_ACC = 3;
const H_LOW = 16;
const H_HIGH = 17;
const H_PAN = 18;
const H_LEVEL = 19;

const CC_A = 21; // unused as a channel controller: only the EFX control sees it
const CC_B = 22;

const at = TPQ / 2 + 2;

function file(type, setup) {
    return buildFile([
        tempo(120),
        gsModeOn(0),
        program(TPQ / 4, CH, 80),
        efxAssign(TPQ / 2),
        efxType(TPQ / 2 + 1, type),
        ...setup,
        ...phrase()
    ]);
}

/** Parameters, then the sources at "depth" on CC_A and CC_B, then the ramps;
 *  the same file with the ramps and no sources is its pair.  A null value in
 *  a triple keeps the program's default for that parameter. */
function controlOn(type, setup, triples, depth = 127) {
    const control = [];
    triples.forEach(([which, param, value], i) => {
        const base = at + 1 + i * 3;
        if (value !== null) control.push(efxParam(base, param, value));
        control.push(efxControlSource(base + 1, which, i === 0 ? CC_A : CC_B));
        control.push(efxControlDepth(base + 2, which, depth));
    });
    return file(type, [
        ...setup,
        ...control,
        ...ramp(CC_A, TPQ, 0, 127),
        ...ramp(CC_B, TPQ, 0, 127)
    ]);
}

function controlOff(type, setup) {
    return file(type, [...setup, ...ramp(CC_A, TPQ, 0, 127), ...ramp(CC_B, TPQ, 0, 127)]);
}

/** A parameter, then a 127 that the limit must refuse: the pair shows the
 *  refused write leaves the first value standing. */
function thenReject(type, index, value) {
    return file(type, [efxParam(at, index, value), efxParam(at + 1, index, 127)]);
}

const files = {
    // Fallback reference: what a type the engine does not know renders as.
    "gs_efx_hz_thru.mid": file(THRU, []),

    // ── Humanizer (01 03) ──────────────────────────────────────────────────
    // Defaults: drive 0x30, drive switch 1, vowel a, accel 0x7f (32 ms),
    // output EQ 0x40 / 0x40, pan 0x40, level 0x7f.
    "gs_efx_hz_base.mid": file(HZ, []),
    // Writing the defaults back: same render.
    "gs_efx_hz_d48.mid": file(HZ, [efxParam(at, H_DRIVE, 48)]),
    "gs_efx_hz_sw1.mid": file(HZ, [efxParam(at, H_SW, 1)]),
    "gs_efx_hz_v0.mid": file(HZ, [efxParam(at, H_V, 0)]),
    "gs_efx_hz_a127.mid": file(HZ, [efxParam(at, H_ACC, 127)]),
    "gs_efx_hz_lg64.mid": file(HZ, [efxParam(at, H_LOW, 64)]),
    "gs_efx_hz_hg64.mid": file(HZ, [efxParam(at, H_HIGH, 64)]),
    "gs_efx_hz_pan64.mid": file(HZ, [efxParam(at, H_PAN, 64)]),
    "gs_efx_hz_lev127.mid": file(HZ, [efxParam(at, H_LEVEL, 127)]),
    // The drive: 0 counts as 1, and the other steps are each different.
    "gs_efx_hz_d0.mid": file(HZ, [efxParam(at, H_DRIVE, 0)]),
    "gs_efx_hz_d1.mid": file(HZ, [efxParam(at, H_DRIVE, 1)]),
    "gs_efx_hz_d32.mid": file(HZ, [efxParam(at, H_DRIVE, 32)]),
    "gs_efx_hz_d127.mid": file(HZ, [efxParam(at, H_DRIVE, 127)]),
    // The drive switch: 0 selects the dry DC-blocked path (both paths run,
    // so the drive itself is only inaudible on the output, not bypassed);
    // its limit of 1 refuses 127, and the refusal leaves a written 0 in
    // place.
    "gs_efx_hz_sw0.mid": file(HZ, [efxParam(at, H_SW, 0)]),
    "gs_efx_hz_sw0_d127.mid": file(HZ, [efxParam(at, H_SW, 0), efxParam(at + 1, H_DRIVE, 127)]),
    "gs_efx_hz_sw0_then_rej.mid": thenReject(HZ, H_SW, 0),
    "gs_efx_hz_sw_rej.mid": file(HZ, [efxParam(at, H_SW, 127)]),
    // The vowels a, i, u, e, o; a write of 5 is refused and stays at a.
    "gs_efx_hz_v1.mid": file(HZ, [efxParam(at, H_V, 1)]),
    "gs_efx_hz_v2.mid": file(HZ, [efxParam(at, H_V, 2)]),
    "gs_efx_hz_v3.mid": file(HZ, [efxParam(at, H_V, 3)]),
    "gs_efx_hz_v4.mid": file(HZ, [efxParam(at, H_V, 4)]),
    "gs_efx_hz_v5.mid": file(HZ, [efxParam(at, H_V, 5)]),
    // The accel only sets the crossfade's rate: with no vowel change it is
    // inaudible, and with one written before the notes it moves the fade
    // into the music.  The default 127 finishes the fade before the notes
    // start, so it is the bare vowel render.
    "gs_efx_hz_a0.mid": file(HZ, [efxParam(at, H_ACC, 0)]),
    "gs_efx_hz_v2_a0.mid": file(HZ, [efxParam(at, H_V, 2), efxParam(at + 1, H_ACC, 0)]),
    "gs_efx_hz_v2_a64.mid": file(HZ, [efxParam(at, H_V, 2), efxParam(at + 1, H_ACC, 64)]),
    "gs_efx_hz_v2_a127.mid": file(HZ, [efxParam(at, H_V, 2), efxParam(at + 1, H_ACC, 127)]),
    // A vowel changed mid-phrase: the crossfade dips through the halfway
    // point, where the two banks subtract.
    "gs_efx_hz_vfade.mid": file(HZ, [efxParam(at, H_V, 2), efxParam(TPQ + TPQ * 2, H_V, 4)]),
    // The shelf gains clamp at plus and minus 12 dB.
    "gs_efx_hz_low0.mid": file(HZ, [efxParam(at, H_LOW, 0)]),
    "gs_efx_hz_low1.mid": file(HZ, [efxParam(at, H_LOW, 1)]),
    "gs_efx_hz_high113.mid": file(HZ, [efxParam(at, H_HIGH, 113)]),
    "gs_efx_hz_high127.mid": file(HZ, [efxParam(at, H_HIGH, 127)]),
    // The pan ladder; the output level gates everything after it.
    "gs_efx_hz_pan0.mid": file(HZ, [efxParam(at, H_PAN, 0)]),
    "gs_efx_hz_pan127.mid": file(HZ, [efxParam(at, H_PAN, 127)]),
    "gs_efx_hz_lev0.mid": file(HZ, [efxParam(at, H_LEVEL, 0)]),
    "gs_efx_hz_lev64.mid": file(HZ, [efxParam(at, H_LEVEL, 64)]),
    "gs_efx_hz_lev0_pan127.mid": file(HZ, [efxParam(at, H_LEVEL, 0), efxParam(at + 1, H_PAN, 127)]),
    // Control source 1 on the vowel: at depth 127 it walks a up to o, at
    // vowel a a downward source (depth 1) cannot move it, and at vowel o
    // no source can move it up.
    "gs_efx_hz_vowel_on.mid": controlOn(HZ, [], [[1, H_V, null]]),
    "gs_efx_hz_vowel_off.mid": controlOff(HZ, []),
    "gs_efx_hz_vowel_neg_on.mid": controlOn(HZ, [], [[1, H_V, null]], 1),
    "gs_efx_hz_vowel_top_on.mid": controlOn(HZ, [efxParam(at, H_V, 4)], [[1, H_V, null]]),
    "gs_efx_hz_vowel_top_off.mid": controlOff(HZ, [efxParam(at, H_V, 4)]),
    // Control source 2 on the level (parameter 20): at its default of 127
    // an upward source cannot move it; at depth 1 it sweeps to silence.
    "gs_efx_hz_level_top_on.mid": controlOn(HZ, [], [[2, H_LEVEL, null]]),
    "gs_efx_hz_level_neg_on.mid": controlOn(HZ, [], [[2, H_LEVEL, null]], 1)
};

const outDir = path.resolve(
    process.argv[2] ?? path.join(path.dirname(fileURLToPath(import.meta.url)), "efx_humanizer")
);
await fs.mkdir(outDir, { recursive: true });
for (const [name, bytes] of Object.entries(files)) {
    await fs.writeFile(path.join(outDir, name), bytes);
    console.log(`${name} -> ${path.join(outDir, name)}`);
}
