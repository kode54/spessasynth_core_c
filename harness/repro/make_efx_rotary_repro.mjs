#!/usr/bin/env node
/**
 * GS rotary reproducer: Rotary (01 22).
 *
 * Upstream's JS engine has this type, so the SNR gate can compare it, but a
 * verdict says nothing about whether the rotors actually turn.  Engagement is
 * proven on the C side alone — render each file with build/ss_render_c and
 * check that the md5s group exactly where the mechanisms predict:
 *
 *   - the speed (param 11) only picks between the slow and fast rate columns,
 *     and the choice is "64 and above is fast": with the two columns set to the
 *     same rates, the speed cannot matter, so speed 0, 63 and 127 agree;
 *   - the acceleration (params 3, 7) only ramps a speed that changes.  With no
 *     control source moving the speed the rotors start at their target (the
 *     settle of a type select), so accel 0 and 127 agree with the default; with
 *     a control sweep across the slow/fast boundary they do not;
 *   - the control offset is added and clamped, not wrapped: at depth 1 the
 *     offset is minus the controller value, so from a speed of 0 it cannot move
 *     and the render is bit-identical to the same file with no control source
 *     at all (and to the default, which is also slow).  From a speed of 64 the
 *     same source crosses the boundary and the render moves;
 *   - the crossover: with both line levels at 0 (params 4, 8) both lines are
 *     silent, which is the same digital silence as a level of 0; with only the
 *     horn level at 0 the separation (param 9) and the horn rate column (param
 *     5) run nothing, and with only the drum level at 0 the drum rate column
 *     (param 1) runs nothing;
 *   - the 2-band EQ's gain is clamped at +-12 dB, so 0 and 52 agree, and 76 and
 *     127 agree, on either band;
 *   - EFX control source 1 (the speed) and source 2 (the level) both move: the
 *     same parameters and the same CC traffic without the sources is a
 *     different render.
 *
 * The control sources use the unused CCs 21 and 22 rather than 7 or 10, so the
 * "off" member of a pair differs from the "on" member only through the EFX
 * control path.
 *
 *   node make_efx_rotary_repro.mjs [outdir]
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
const efxParam = (tick, a3, value) => gs(tick, 0x40, EFX, a3, [value]);
const efxControlSource = (tick, which, source) => gs(tick, 0x40, EFX, 0x1b + (which - 1) * 2, [source]);
const efxControlDepth = (tick, which, depth) => gs(tick, 0x40, EFX, 0x1c + (which - 1) * 2, [depth]);

/** A sustained pad: the rotors need seconds enough to reach their rate, and
 *  the Doppler reads need a steady input. */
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

const ROTARY = 0x0122;
const THRU = 0x0000;

// Parameters (DT1 a3 = parameter number + 2): the drum (low) and horn (high)
// rotors' slow and fast rates, their acceleration, their line levels, the
// horn's separation, the speed switch, the 2-band EQ and the level.
const DRUM_SLOW = 0x03;
const DRUM_FAST = 0x04;
const DRUM_ACCEL = 0x05;
const DRUM_LEVEL = 0x06;
const HORN_SLOW = 0x07;
const HORN_FAST = 0x08;
const HORN_ACCEL = 0x09;
const HORN_LEVEL = 0x0a;
const SEP = 0x0b;
const SPEED = 0x0d;
const EQ_LOW = 0x13;
const EQ_HIGH = 0x14;
const LEVEL = 0x16;

const CC_A = 21; // unused as a channel controller: only the EFX control sees it
const CC_B = 22;

function file(events) {
    return buildFile([tempo(120), gsModeOn(0), program(TPQ / 4, CH, 80), ...events]);
}

/** Assign, select the type, then the parameter traffic and the phrase. */
function efxCase(type, setup) {
    return [efxAssign(TPQ / 2), efxType(TPQ / 2 + 1, type), ...setup, ...phrase()];
}

const at = TPQ / 2 + 2;

/** Source 1 moves the speed, source 2 the level, both at depth 127. */
function controlPair(type, setup) {
    return file(efxCase(type, [
        ...setup,
        efxControlSource(at + 1, 1, CC_A), efxControlDepth(at + 2, 1, 127),
        efxControlSource(at + 3, 2, CC_B), efxControlDepth(at + 4, 2, 127),
        ...ramp(CC_A, TPQ, 0, 127), ...ramp(CC_B, TPQ, 0, 127)
    ]));
}

/** The same file with the same parameters and the same CC traffic, but with no
 *  control sources at all. */
function controlOff(type, setup) {
    return file(efxCase(type, [...setup, ...ramp(CC_A, TPQ, 0, 127), ...ramp(CC_B, TPQ, 0, 127)]));
}

/** Source 1 at the shallowest depth: (1 - 64) x value / 63 is -value. */
function negativeSpeedControl(type, speedValue) {
    return file(efxCase(type, [
        efxParam(at, SPEED, speedValue),
        efxControlSource(at + 1, 1, CC_A), efxControlDepth(at + 2, 1, 1),
        ...ramp(CC_A, TPQ, 0, 127)
    ]));
}

const files = {
    // Fallback reference: what a type the engine does not know renders as.
    "gs_efx_rt_thru.mid": file(efxCase(THRU, [])),

    // ── Defaults and the speed column ──────────────────────────────────────
    // Defaults: drum slow 0x06 fast 0x71 accel 0x18 level 0x7f, horn slow 0x11
    // fast 0x78 accel 0x58 level 0x40, separation 0x60, speed 0 (slow), EQ
    // 0x40/0x40, level 0x7f.
    "gs_efx_rt_base.mid": file(efxCase(ROTARY, [])),
    // The speed only selects: 63 is slow, 64 fast, and the two columns are the
    // defaults, so these differ.
    "gs_efx_rt_spd63.mid": file(efxCase(ROTARY, [efxParam(at, SPEED, 63)])),
    "gs_efx_rt_spd64.mid": file(efxCase(ROTARY, [efxParam(at, SPEED, 64)])),
    // Both columns at the same rates (slow = fast per rotor): the choice cannot
    // matter, so all three speeds agree bit for bit.
    "gs_efx_rt_eqr_slow.mid": file(efxCase(ROTARY, [
        efxParam(at, DRUM_SLOW, 0x40), efxParam(at, DRUM_FAST, 0x40),
        efxParam(at, HORN_SLOW, 0x10), efxParam(at, HORN_FAST, 0x10),
        efxParam(at, SPEED, 0)
    ])),
    "gs_efx_rt_eqr_mid.mid": file(efxCase(ROTARY, [
        efxParam(at, DRUM_SLOW, 0x40), efxParam(at, DRUM_FAST, 0x40),
        efxParam(at, HORN_SLOW, 0x10), efxParam(at, HORN_FAST, 0x10),
        efxParam(at, SPEED, 63)
    ])),
    "gs_efx_rt_eqr_fast.mid": file(efxCase(ROTARY, [
        efxParam(at, DRUM_SLOW, 0x40), efxParam(at, DRUM_FAST, 0x40),
        efxParam(at, HORN_SLOW, 0x10), efxParam(at, HORN_FAST, 0x10),
        efxParam(at, SPEED, 127)
    ])),

    // ── The acceleration ramps only a changing speed ───────────────────────
    // No control source moves the speed, so the rotors start at their target
    // (as after a type select) and the time constant is never used: both agree
    // with base.
    "gs_efx_rt_acc0.mid": file(efxCase(ROTARY, [
        efxParam(at, DRUM_ACCEL, 0), efxParam(at, HORN_ACCEL, 0)
    ])),
    "gs_efx_rt_acc127.mid": file(efxCase(ROTARY, [
        efxParam(at, DRUM_ACCEL, 127), efxParam(at, HORN_ACCEL, 127)
    ])),
    // The same CC traffic with no control source at all: also base.
    "gs_efx_rt_sweep_off.mid": controlOff(ROTARY, []),
    // With source 1 sweeping the speed across the slow/fast boundary the time
    // constant is everything: 8.192 s against 32 ms.
    "gs_efx_rt_slew_slow.mid": file(efxCase(ROTARY, [
        efxParam(at, SPEED, 0x20), efxParam(at, DRUM_ACCEL, 0), efxParam(at, HORN_ACCEL, 0),
        efxControlSource(at + 1, 1, CC_A), efxControlDepth(at + 2, 1, 127),
        ...ramp(CC_A, TPQ, 0, 127)
    ])),
    "gs_efx_rt_slew_fast.mid": file(efxCase(ROTARY, [
        efxParam(at, SPEED, 0x20), efxParam(at, DRUM_ACCEL, 127), efxParam(at, HORN_ACCEL, 127),
        efxControlSource(at + 1, 1, CC_A), efxControlDepth(at + 2, 1, 127),
        ...ramp(CC_A, TPQ, 0, 127)
    ])),
    // The offset is clamped, not wrapped: at depth 1 it is minus the controller
    // value, so from a speed of 0 it cannot move at all — identical to the same
    // file with no source, and to base (whose speed is also slow).
    "gs_efx_rt_nc0_on.mid": negativeSpeedControl(ROTARY, 0),
    "gs_efx_rt_nc0_off.mid": file(efxCase(ROTARY, [
        efxParam(at, SPEED, 0), ...ramp(CC_A, TPQ, 0, 127)
    ])),
    // From a speed of 64 the same source crosses into the slow column.
    "gs_efx_rt_nc64_on.mid": negativeSpeedControl(ROTARY, 64),
    "gs_efx_rt_nc64_off.mid": file(efxCase(ROTARY, [
        efxParam(at, SPEED, 64), ...ramp(CC_A, TPQ, 0, 127)
    ])),

    // ── The crossover and the line levels ─────────────────────────────────
    // The drum line alone (the horn level at 0) and the horn line alone.
    "gs_efx_rt_lowoff.mid": file(efxCase(ROTARY, [efxParam(at, DRUM_LEVEL, 0)])),
    "gs_efx_rt_highoff.mid": file(efxCase(ROTARY, [efxParam(at, HORN_LEVEL, 0)])),
    // Both lines silent: the same digital silence as a level of 0.
    "gs_efx_rt_bothoff.mid": file(efxCase(ROTARY, [
        efxParam(at, DRUM_LEVEL, 0), efxParam(at, HORN_LEVEL, 0)
    ])),
    "gs_efx_rt_mute.mid": file(efxCase(ROTARY, [efxParam(at, LEVEL, 0)])),
    // The separation and the horn rate column run only the horn microphones, so
    // with the horn level at 0 they cannot matter.
    "gs_efx_rt_sep0.mid": file(efxCase(ROTARY, [efxParam(at, SEP, 0)])),
    "gs_efx_rt_sep127.mid": file(efxCase(ROTARY, [efxParam(at, SEP, 127)])),
    "gs_efx_rt_sep0_hoff.mid": file(efxCase(ROTARY, [
        efxParam(at, HORN_LEVEL, 0), efxParam(at, SEP, 0)
    ])),
    "gs_efx_rt_sep127_hoff.mid": file(efxCase(ROTARY, [
        efxParam(at, HORN_LEVEL, 0), efxParam(at, SEP, 127)
    ])),
    "gs_efx_rt_hrate0_hoff.mid": file(efxCase(ROTARY, [
        efxParam(at, HORN_LEVEL, 0), efxParam(at, HORN_SLOW, 0)
    ])),
    "gs_efx_rt_hrate127_hoff.mid": file(efxCase(ROTARY, [
        efxParam(at, HORN_LEVEL, 0), efxParam(at, HORN_SLOW, 127)
    ])),
    // The drum rate column runs only the drum line, so with the drum level at 0
    // it cannot matter.
    "gs_efx_rt_drate0.mid": file(efxCase(ROTARY, [efxParam(at, DRUM_SLOW, 0)])),
    "gs_efx_rt_drate127.mid": file(efxCase(ROTARY, [efxParam(at, DRUM_SLOW, 127)])),
    "gs_efx_rt_drate0_loff.mid": file(efxCase(ROTARY, [
        efxParam(at, DRUM_LEVEL, 0), efxParam(at, DRUM_SLOW, 0)
    ])),
    "gs_efx_rt_drate127_loff.mid": file(efxCase(ROTARY, [
        efxParam(at, DRUM_LEVEL, 0), efxParam(at, DRUM_SLOW, 127)
    ])),
    // The horn column still runs with the drum line off.
    "gs_efx_rt_hrate0_loff.mid": file(efxCase(ROTARY, [
        efxParam(at, DRUM_LEVEL, 0), efxParam(at, HORN_SLOW, 0)
    ])),
    "gs_efx_rt_hrate127_loff.mid": file(efxCase(ROTARY, [
        efxParam(at, DRUM_LEVEL, 0), efxParam(at, HORN_SLOW, 127)
    ])),

    // ── The EQ shelves clamp at +-12 dB ───────────────────────────────────
    "gs_efx_rt_eqlo0.mid": file(efxCase(ROTARY, [efxParam(at, EQ_LOW, 0)])),
    "gs_efx_rt_eqlo52.mid": file(efxCase(ROTARY, [efxParam(at, EQ_LOW, 52)])),
    "gs_efx_rt_eqlo76.mid": file(efxCase(ROTARY, [efxParam(at, EQ_LOW, 76)])),
    "gs_efx_rt_eqlo127.mid": file(efxCase(ROTARY, [efxParam(at, EQ_LOW, 127)])),
    "gs_efx_rt_eqhi0.mid": file(efxCase(ROTARY, [efxParam(at, EQ_HIGH, 0)])),
    "gs_efx_rt_eqhi52.mid": file(efxCase(ROTARY, [efxParam(at, EQ_HIGH, 52)])),
    "gs_efx_rt_eqhi76.mid": file(efxCase(ROTARY, [efxParam(at, EQ_HIGH, 76)])),
    "gs_efx_rt_eqhi127.mid": file(efxCase(ROTARY, [efxParam(at, EQ_HIGH, 127)])),

    // ── EFX control sources 1 (speed) and 2 (level) ───────────────────────
    // Source 1 moves the speed from 0x20 up through the boundary, source 2 the
    // level from 0x40 up to its clamp.
    "gs_efx_rt_cc_on.mid": controlPair(ROTARY, [
        efxParam(at, SPEED, 0x20), efxParam(at, LEVEL, 0x40)
    ]),
    "gs_efx_rt_cc_off.mid": controlOff(ROTARY, [
        efxParam(at, SPEED, 0x20), efxParam(at, LEVEL, 0x40)
    ])
};

const outDir = path.resolve(
    process.argv[2] ?? path.join(path.dirname(fileURLToPath(import.meta.url)), "efx_rotary")
);
await fs.mkdir(outDir, { recursive: true });
for (const [name, bytes] of Object.entries(files)) {
    await fs.writeFile(path.join(outDir, name), bytes);
    console.log(`${name} -> ${path.join(outDir, name)}`);
}
