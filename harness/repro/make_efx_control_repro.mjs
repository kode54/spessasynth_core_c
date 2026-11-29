#!/usr/bin/env node
/**
 * GS EFX CONTROL SOURCE 1/2 reproducers (DT1 address 40 03 1b-1e).
 *
 * Upstream's generated corpus sets EFX types and their parameters but never a
 * control source, so the CC / channel pressure / pitch bend feed into the
 * insertion block is unmeasured there.  Each file below moves one parameter of
 * one EFX type through one control source, so a difference between the two
 * engines points at one mechanism: the source match, the depth scale, the
 * signed pitch-bend value (and its wrap through a signed byte), or the offsets
 * carrying over an EFX type change.
 *
 *   node make_efx_control_repro.mjs [outdir]
 */

import * as fs from "node:fs/promises";
import * as path from "node:path";
import { fileURLToPath } from "node:url";
import {
    TPQ,
    buildFile,
    cc,
    channelPressure,
    gs,
    noteOff,
    noteOn,
    pitchBend,
    program,
    tempo
} from "../tools/midi_writer.mjs";

const CH = 0;
const PART = 0x41; // tone-map part 1: address 40 41, part index 1 -> MIDI channel 0
const EFX = 0x03; // DT1 a2: the EFX parameter group

/** GS mode on, as every upstream EFX test sends first: 40 00 7f 00. */
const gsModeOn = (tick) => gs(tick, 0x40, 0x00, 0x7f, [0]);

/** EFX type: 16-bit MSB then LSB (a3 00). */
const efxType = (tick, type) => gs(tick, 0x40, EFX, 0x00, [(type >> 8) & 0x7f, type & 0x7f]);

/** Control source 1/2 and depth 1/2: a3 1b-1e, source then depth per slot. */
const efxControlSource = (tick, which, source) => gs(tick, 0x40, EFX, 0x1b + (which - 1) * 2, [source]);
const efxControlDepth = (tick, which, depth) => gs(tick, 0x40, EFX, 0x1c + (which - 1) * 2, [depth]);

/** Route the channel through the insertion block (part parameter 22). */
const efxAssign = (tick) => gs(tick, 0x40, PART, 0x22, [1]);

/** A held chord plus a sustained note: modulation of a filter or a gain needs
 * audio long enough for a slow LFO or a shelf level to be audible. */
function phrase(startTick = TPQ) {
    const events = [];
    for (const [index, note] of [60, 64, 67, 72].entries()) {
        const at = startTick + index * (TPQ / 2);
        events.push(noteOn(at, CH, note, 100));
        events.push(noteOff(at + TPQ * 4, CH, note));
    }
    return events;
}

/** A controller ramp over the length of the phrase. */
function ramp(controller, ticks, from, to, steps = 8) {
    const events = [];
    for (let i = 0; i <= steps; i++) {
        const at = ticks + (i * TPQ * 5) / steps;
        events.push(cc(at, CH, controller, Math.round(from + ((to - from) * i) / steps)));
    }
    return events;
}

/** Pitch wheel ramp, 14-bit. */
function wheelRamp(ticks, from, to, steps = 8) {
    const events = [];
    for (let i = 0; i <= steps; i++) {
        const at = ticks + (i * TPQ * 5) / steps;
        events.push(pitchBend(at, CH, Math.round(from + ((to - from) * i) / steps)));
    }
    return events;
}

const PHASER = 0x0120;
const AUTO_WAH = 0x0121;
const TREMOLO = 0x0125;
const AUTO_PAN = 0x0126;
const EQUALIZER = 0x0100;

function file(events) {
    return buildFile([tempo(120), gsModeOn(0), program(TPQ / 4, CH, 0), ...events]);
}

/** One EFX case: assign, type, then the control traffic. */
function efxCase(type, setup, at = TPQ / 2) {
    return [efxAssign(at), efxType(at + 1, type), ...setup];
}

const files = {
    // Phaser (0x20): control source 2 = CC 1 (modulation), full depth, moves the
    // rate.  Source 1 stays off.
    "gs_efx_ph_rate.mid": file(
        efxCase(PHASER, [
            efxControlSource(TPQ / 2 + 2, 2, 1),
            efxControlDepth(TPQ / 2 + 3, 2, 127),
            ...ramp(1, TPQ, 0, 127),
            ...phrase()
        ])
    ),
    // Phaser: control source 1 = CC 2 at depth 96 moves the manual instead.
    "gs_efx_ph_manual.mid": file(
        efxCase(PHASER, [
            efxControlSource(TPQ / 2 + 2, 1, 2),
            efxControlDepth(TPQ / 2 + 3, 1, 96),
            ...ramp(2, TPQ, 0, 127),
            ...phrase()
        ])
    ),
    // Depth 0 counts as 1 (-100%), so the rate offset runs the other way at the
    // same controller sweep.
    "gs_efx_ph_depth_zero.mid": file(
        efxCase(PHASER, [
            efxControlSource(TPQ / 2 + 2, 2, 1),
            efxControlDepth(TPQ / 2 + 3, 2, 0),
            ...ramp(1, TPQ, 0, 127),
            ...phrase()
        ])
    ),
    // Negative control: source 0 (off) never matches a controller, so the CC
    // ramp must leave the phaser alone.
    "gs_efx_ph_off.mid": file(
        efxCase(PHASER, [
            efxControlSource(TPQ / 2 + 2, 2, 0),
            efxControlDepth(TPQ / 2 + 3, 2, 127),
            ...ramp(1, TPQ, 0, 127),
            ...phrase()
        ])
    ),
    // Tremolo (0x25): source 2 = CC 2 at depth 127 moves the depth.
    "gs_efx_tr_depth.mid": file(
        efxCase(TREMOLO, [
            efxControlSource(TPQ / 2 + 2, 2, 2),
            efxControlDepth(TPQ / 2 + 3, 2, 127),
            ...ramp(2, TPQ, 0, 127),
            ...phrase()
        ])
    ),
    // Auto pan (0x26), the tremolo body with the pan flag: source 1 = channel
    // pressure (0x70) moves the rate.
    "gs_efx_pan_pressure.mid": file(
        efxCase(AUTO_PAN, [
            efxControlSource(TPQ / 2 + 2, 1, 0x70),
            efxControlDepth(TPQ / 2 + 3, 1, 112),
            channelPressure(TPQ, CH, 0),
            channelPressure(TPQ * 2, CH, 48),
            channelPressure(TPQ * 3, CH, 96),
            channelPressure(TPQ * 4, CH, 127),
            ...phrase()
        ])
    ),
    // Auto wah (0x21): source 1 = pitch bend (0x71), full depth, moves the
    // manual.  The wheel value is centered and signed, so the sweep crosses zero.
    "gs_efx_aw_pitch.mid": file(
        efxCase(AUTO_WAH, [
            efxControlSource(TPQ / 2 + 2, 1, 0x71),
            efxControlDepth(TPQ / 2 + 3, 1, 127),
            ...wheelRamp(TPQ, 8192, 16383),
            ...phrase()
        ])
    ),
    // The same wheel at depth 1: fully down is -128, times (1-64)/63 = +128,
    // which wraps through the signed byte to -128 instead of clamping.
    "gs_efx_aw_pitch_wrap.mid": file(
        efxCase(AUTO_WAH, [
            efxControlSource(TPQ / 2 + 2, 1, 0x71),
            efxControlDepth(TPQ / 2 + 3, 1, 1),
            ...wheelRamp(TPQ, 8192, 0),
            ...phrase()
        ])
    ),
    // Control-free baselines for the two wheel sweeps above: the wheel bends the
    // notes themselves, so these separate a wheel-driven port difference from a
    // difference in the EFX control path.
    "gs_efx_aw_wheel_only.mid": file(
        efxCase(AUTO_WAH, [...wheelRamp(TPQ, 8192, 16383), ...phrase()])
    ),
    "gs_efx_aw_wrap_only.mid": file(
        efxCase(AUTO_WAH, [...wheelRamp(TPQ, 8192, 0), ...phrase()])
    ),
    // Equalizer (0x00): source 1 = CC 11 at depth 127 moves the output level.
    "gs_efx_seq_level.mid": file(
        efxCase(EQUALIZER, [
            efxControlSource(TPQ / 2 + 2, 1, 11),
            efxControlDepth(TPQ / 2 + 3, 1, 127),
            ...ramp(11, TPQ, 0, 127),
            ...phrase()
        ])
    ),
    // The offsets carry across an EFX type change: phaser under CC 2, then the
    // type becomes auto wah, whose manual is the parameter source 1 moves.  A
    // type change that dropped the control state would leave the second half
    // unmodulated.
    "gs_efx_type_carry.mid": file(
        efxCase(PHASER, [
            efxControlSource(TPQ / 2 + 2, 1, 2),
            efxControlDepth(TPQ / 2 + 3, 1, 112),
            ...ramp(2, TPQ, 0, 127, 4),
            efxType(TPQ * 3 + 2, AUTO_WAH),
            ...ramp(2, TPQ * 3 + 3, 127, 0, 4),
            ...phrase()
        ])
    ),
    // A depth written after the controller keeps its old offset until the next
    // matching controller (Sound Canvas VA behaviour).
    "gs_efx_depth_late.mid": file(
        efxCase(PHASER, [
            efxControlSource(TPQ / 2 + 2, 2, 1),
            efxControlDepth(TPQ / 2 + 3, 2, 64),
            cc(TPQ, CH, 1, 96),
            efxControlDepth(TPQ * 2, 2, 127),
            ...ramp(1, TPQ * 3, 96, 16, 4),
            ...phrase()
        ])
    )
};

const outDir = path.resolve(
    process.argv[2] ?? path.join(path.dirname(fileURLToPath(import.meta.url)), "efx")
);
await fs.mkdir(outDir, { recursive: true });
for (const [name, bytes] of Object.entries(files)) {
    await fs.writeFile(path.join(outDir, name), bytes);
    console.log(`${name} -> ${path.join(outDir, name)}`);
}
