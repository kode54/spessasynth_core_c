#!/usr/bin/env node
/**
 * GS Triple Tap (01 52), Quad Tap (01 53) and Time Ctrl Delay (01 54)
 * reproducers.
 *
 * Like the earlier GS EFX batches, these types are absent from the JS engine's
 * legacy insertion list, so the SNR gate cannot speak for them: the JS side
 * renders every file here as thru.  Engagement is proven on the C side alone —
 * render each file with build/ss_render_c and check that the md5s group exactly
 * where the mechanisms predict (a delay parameter of 115 and 127 bit-identical
 * because both clamp to 115, an HF damp of 120 bypassing like the 0x7f default,
 * a balance of 0 leaving only the shared dry stage so that all three types agree
 * bit for bit, a level of 0 all silence) and that the per-channel energies match
 * the tap gains (Quad Tap's mirror pans, Triple Tap's center-to-both-sides).
 *
 * The control sources use the unused CCs 21 and 22 rather than 7 or 10, so the
 * "off" member of a pair differs from the "on" member only through the EFX
 * control path.
 *
 *   node make_efx_tap_repro.mjs [outdir]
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

/** A sustained pad: the echoes need a steady input and seconds to build, and
 *  Time Ctrl Delay needs time for its delay to slew toward its target. */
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

const TRIPLE = 0x0152;
const QUAD = 0x0153;
const TCTRL = 0x0154;
const THRU = 0x0000;

// Triple Tap: 1 delay center, 2 delay left, 3 delay right (Dly1, clamped to
// 115), 4 feedback, 5-7 level center, left, right, 8 HF damp.
const T_DELAY_1 = 0x03;
const T_FEEDBACK = 0x06;
const T_LEVEL_C = 0x07;
const T_LEVEL_L = 0x08;
const T_LEVEL_R = 0x09;
const T_HF = 0x0a;

// Quad Tap: 1-4 delays, 5-8 levels, 9 feedback, 10 HF damp.
const Q_DELAY_1 = 0x03;
const Q_LEVEL_1 = 0x07;
const Q_LEVEL_2 = 0x08;
const Q_LEVEL_3 = 0x09;
const Q_LEVEL_4 = 0x0a;
const Q_FEEDBACK = 0x0b;
const Q_HF = 0x0c;

// Time Ctrl Delay: 1 delay (Dly2), 2 acceleration, 3 feedback, 4 HF damp,
// 5 pan.
const C_DELAY = 0x03;
const C_ACCEL = 0x04;
const C_FEEDBACK = 0x05;
const C_HF = 0x06;
const C_PAN = 0x07;

// All three end with 16 balance, 17 low gain, 18 high gain, 20 level.
const C_BAL = 0x12;
const C_LOW = 0x13;
const C_HIGH = 0x14;
const C_LEVEL = 0x16;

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

/** Control source 1 modulates one parameter, source 2 the balance; the pair
 *  differs only in whether those sources exist. */
function controlPair(type, param1, setup) {
    return file(efxCase(type, [
        efxParam(at, param1, 0x20),
        ...setup,
        ...ramp(CC_A, TPQ, 0, 127),
        ...ramp(CC_B, TPQ, 0, 127)
    ]));
}

/** Control source `which` at the shallowest depth: (1 - 64) x value / 63 is
 *  -value, so the parameter goes down as the controller goes up. */
function negativeControl(which, parameter, value) {
    return [
        efxParam(at, parameter, value),
        efxControlSource(at + 1, which, CC_A), efxControlDepth(at + 2, which, 1),
        ...ramp(CC_A, TPQ, 0, 127)
    ];
}

const files = {
    // Fallback reference: the JS engine renders every file below as this.
    "gs_efx_tp_thru.mid": file(efxCase(THRU, [])),

    // ── Triple Tap (01 52) ─────────────────────────────────────────────────
    // Defaults: delays center 0x14, left 0x00, right 0x07, feedback 0x50, all
    // three levels 0x7f, HF damp 0x7f (Bypass), balance 0x30, EQ 0x40/0x40,
    // level 0x7f.
    "gs_efx_tp_base.mid": file(efxCase(TRIPLE, [])),
    // The Dly1 column is 1000 ms from 115 up, and SC-VA stores the clamped
    // byte, so 115 and 127 are bit-identical; 0 is the column's 200 ms floor.
    "gs_efx_tp_time115.mid": file(efxCase(TRIPLE, [efxParam(at, T_DELAY_1, 115)])),
    "gs_efx_tp_time127.mid": file(efxCase(TRIPLE, [efxParam(at, T_DELAY_1, 127)])),
    "gs_efx_tp_time0.mid": file(efxCase(TRIPLE, [efxParam(at, T_DELAY_1, 0)])),
    // Feedback: 64 is no feedback (one echo train per tap), 0 the same
    // magnitude inverted, 127 the +98 % regenerative loop.
    "gs_efx_tp_fb64.mid": file(efxCase(TRIPLE, [efxParam(at, T_FEEDBACK, 64)])),
    "gs_efx_tp_fb0.mid": file(efxCase(TRIPLE, [efxParam(at, T_FEEDBACK, 0)])),
    "gs_efx_tp_fb127.mid": file(efxCase(TRIPLE, [efxParam(at, T_FEEDBACK, 127)])),
    // The HF damp is Bypass from 120 on, so 120 reads the same Infinity as the
    // 0x7f default (bit-identical to base); 0 is its 315 Hz corner.
    "gs_efx_tp_hf120.mid": file(efxCase(TRIPLE, [efxParam(at, T_HF, 120)])),
    "gs_efx_tp_hf0.mid": file(efxCase(TRIPLE, [efxParam(at, T_HF, 0)])),
    // The tap gains: the center goes to both sides, the other two to one side
    // each, so silencing one moves only that side.
    "gs_efx_tp_lvl_c0.mid": file(efxCase(TRIPLE, [efxParam(at, T_LEVEL_C, 0)])),
    "gs_efx_tp_lvl_l0.mid": file(efxCase(TRIPLE, [efxParam(at, T_LEVEL_L, 0)])),
    "gs_efx_tp_lvl_r0.mid": file(efxCase(TRIPLE, [efxParam(at, T_LEVEL_R, 0)])),
    // Only the center tap: equal echo energy on both sides.
    "gs_efx_tp_center.mid": file(efxCase(TRIPLE, [
        efxParam(at, T_LEVEL_L, 0), efxParam(at, T_LEVEL_R, 0), efxParam(at, C_BAL, 127)
    ])),
    // Balance 0: the dry stage alone, which every GS type shares.
    "gs_efx_tp_dry.mid": file(efxCase(TRIPLE, [efxParam(at, C_BAL, 0)])),
    "gs_efx_tp_wet.mid": file(efxCase(TRIPLE, [efxParam(at, C_BAL, 127)])),
    // Level 0: the whole effect, dry included, is silent.
    "gs_efx_tp_mute.mid": file(efxCase(TRIPLE, [efxParam(at, C_LEVEL, 0)])),
    // EFX control source 1 -> feedback (param 4), source 2 -> balance.
    "gs_efx_tp_cc_on.mid": file(efxCase(TRIPLE, [
        efxParam(at, T_FEEDBACK, 0x20),
        efxControlSource(at + 1, 1, CC_A), efxControlDepth(at + 2, 1, 127),
        efxControlSource(at + 3, 2, CC_B), efxControlDepth(at + 4, 2, 127),
        ...ramp(CC_A, TPQ, 0, 127), ...ramp(CC_B, TPQ, 0, 127)
    ])),
    "gs_efx_tp_cc_off.mid": file(efxCase(TRIPLE, [
        efxParam(at, T_FEEDBACK, 0x20),
        ...ramp(CC_A, TPQ, 0, 127), ...ramp(CC_B, TPQ, 0, 127)
    ])),

    // ── Quad Tap (01 53) ───────────────────────────────────────────────────
    // Defaults: delays 0x3c, 0x14, 0x28, 0x00; levels all 0x7f; feedback 0x50;
    // HF damp 0x7f (Bypass); balance 0x30; EQ 0x40/0x40; level 0x7f.
    "gs_efx_tq_base.mid": file(efxCase(QUAD, [])),
    // The same 115 clamp on this type's first delay.
    "gs_efx_tq_time115.mid": file(efxCase(QUAD, [efxParam(at, Q_DELAY_1, 115)])),
    "gs_efx_tq_time127.mid": file(efxCase(QUAD, [efxParam(at, Q_DELAY_1, 127)])),
    // Feedback again.
    "gs_efx_tq_fb0.mid": file(efxCase(QUAD, [efxParam(at, Q_FEEDBACK, 0)])),
    "gs_efx_tq_fb64.mid": file(efxCase(QUAD, [efxParam(at, Q_FEEDBACK, 64)])),
    "gs_efx_tq_fb127.mid": file(efxCase(QUAD, [efxParam(at, Q_FEEDBACK, 127)])),
    // HF damp 120 bypasses like the default; 0 damps the loop to 315 Hz.
    "gs_efx_tq_hf120.mid": file(efxCase(QUAD, [efxParam(at, Q_HF, 120)])),
    "gs_efx_tq_hf0.mid": file(efxCase(QUAD, [efxParam(at, Q_HF, 0)])),
    // The mirror pans: tap 1 is -103/128 left and 25/128 right, tap 4 the
    // other way round.  With the wet path alone, tap 1's left energy must equal
    // tap 4's right energy and vice versa.
    "gs_efx_tq_tap1.mid": file(efxCase(QUAD, [
        efxParam(at, Q_LEVEL_2, 0), efxParam(at, Q_LEVEL_3, 0),
        efxParam(at, Q_LEVEL_4, 0), efxParam(at, C_BAL, 127)
    ])),
    "gs_efx_tq_tap4.mid": file(efxCase(QUAD, [
        efxParam(at, Q_LEVEL_1, 0), efxParam(at, Q_LEVEL_2, 0),
        efxParam(at, Q_LEVEL_3, 0), efxParam(at, C_BAL, 127)
    ])),
    // The inner pair, 77/128 and 51/128, both positive on their main side.
    "gs_efx_tq_tap23.mid": file(efxCase(QUAD, [
        efxParam(at, Q_LEVEL_1, 0), efxParam(at, Q_LEVEL_4, 0),
        efxParam(at, C_BAL, 127)
    ])),
    // Balance 0: the dry stage alone; 127: the taps alone.
    "gs_efx_tq_dry.mid": file(efxCase(QUAD, [efxParam(at, C_BAL, 0)])),
    "gs_efx_tq_wet.mid": file(efxCase(QUAD, [efxParam(at, C_BAL, 127)])),
    // Level 0: silence.
    "gs_efx_tq_mute.mid": file(efxCase(QUAD, [efxParam(at, C_LEVEL, 0)])),
    // EFX control source 1 -> feedback (param 9), source 2 -> balance.
    "gs_efx_tq_cc_on.mid": file(efxCase(QUAD, [
        efxParam(at, Q_FEEDBACK, 0x20),
        efxControlSource(at + 1, 1, CC_A), efxControlDepth(at + 2, 1, 127),
        efxControlSource(at + 3, 2, CC_B), efxControlDepth(at + 4, 2, 127),
        ...ramp(CC_A, TPQ, 0, 127), ...ramp(CC_B, TPQ, 0, 127)
    ])),
    "gs_efx_tq_cc_off.mid": file(efxCase(QUAD, [
        efxParam(at, Q_FEEDBACK, 0x20),
        ...ramp(CC_A, TPQ, 0, 127), ...ramp(CC_B, TPQ, 0, 127)
    ])),

    // ── Time Ctrl Delay (01 54) ────────────────────────────────────────────
    // Defaults: delay 0x3c (Dly2 x 127/128), acceleration 0x50, feedback 0x50,
    // HF damp 0x7f (Bypass), pan 0x40, balance 0x30, EQ 0x40/0x40, level 0x7f.
    "gs_efx_tc_base.mid": file(efxCase(TCTRL, [])),
    // The acceleration: 0 is an 8.192 s time constant, so the delay time is
    // still climbing through the whole render (a rising echo = a pitch bend);
    // 127 is 32 ms, which reaches the target almost at once.
    "gs_efx_tc_accel0.mid": file(efxCase(TCTRL, [efxParam(at, C_ACCEL, 0)])),
    "gs_efx_tc_accel127.mid": file(efxCase(TCTRL, [efxParam(at, C_ACCEL, 127)])),
    // The acceleration groups are 8 values wide, so 0 and 7 share the 1/255
    // word and 120 and 127 the 255/255 one.
    "gs_efx_tc_accel7.mid": file(efxCase(TCTRL, [efxParam(at, C_ACCEL, 7)])),
    "gs_efx_tc_accel120.mid": file(efxCase(TCTRL, [efxParam(at, C_ACCEL, 120)])),
    // The Dly2 column is 200 to 1000 ms with no 115 clamp here.
    "gs_efx_tc_delay0.mid": file(efxCase(TCTRL, [efxParam(at, C_DELAY, 0)])),
    "gs_efx_tc_delay127.mid": file(efxCase(TCTRL, [efxParam(at, C_DELAY, 127)])),
    // Feedback again.
    "gs_efx_tc_fb0.mid": file(efxCase(TCTRL, [efxParam(at, C_FEEDBACK, 0)])),
    "gs_efx_tc_fb64.mid": file(efxCase(TCTRL, [efxParam(at, C_FEEDBACK, 64)])),
    "gs_efx_tc_fb127.mid": file(efxCase(TCTRL, [efxParam(at, C_FEEDBACK, 127)])),
    // The HF damp is in the loop and in the reads here (a single-tap echo): 120
    // bypasses like the 0x7f default, 0 damps the echo to 315 Hz.
    "gs_efx_tc_hf120.mid": file(efxCase(TCTRL, [efxParam(at, C_HF, 120)])),
    "gs_efx_tc_hf0.mid": file(efxCase(TCTRL, [efxParam(at, C_HF, 0)])),
    // The pan: the echo only, hard left and hard right.
    "gs_efx_tc_pan_left.mid": file(efxCase(TCTRL, [
        efxParam(at, C_PAN, 0), efxParam(at, C_BAL, 127)
    ])),
    "gs_efx_tc_pan_right.mid": file(efxCase(TCTRL, [
        efxParam(at, C_PAN, 127), efxParam(at, C_BAL, 127)
    ])),
    // Balance 0: the dry stage alone; 127: the echo alone.
    "gs_efx_tc_dry.mid": file(efxCase(TCTRL, [efxParam(at, C_BAL, 0)])),
    "gs_efx_tc_wet.mid": file(efxCase(TCTRL, [efxParam(at, C_BAL, 127)])),
    // Level 0: silence.
    "gs_efx_tc_mute.mid": file(efxCase(TCTRL, [efxParam(at, C_LEVEL, 0)])),
    // EFX control source 1 -> delay (param 1, slewing the time), source 2 ->
    // feedback -- unlike the tap delays, the balance takes no control here.
    "gs_efx_tc_cc_on.mid": file(efxCase(TCTRL, [
        efxParam(at, C_DELAY, 0x20), efxParam(at, C_ACCEL, 127),
        efxControlSource(at + 1, 1, CC_A), efxControlDepth(at + 2, 1, 127),
        efxControlSource(at + 3, 2, CC_B), efxControlDepth(at + 4, 2, 127),
        ...ramp(CC_A, TPQ, 0, 127), ...ramp(CC_B, TPQ, 0, 127)
    ])),
    "gs_efx_tc_cc_off.mid": file(efxCase(TCTRL, [
        efxParam(at, C_DELAY, 0x20), efxParam(at, C_ACCEL, 127),
        ...ramp(CC_A, TPQ, 0, 127), ...ramp(CC_B, TPQ, 0, 127)
    ])),

    // ── The control offset's sign ──────────────────────────────────────────
    // A depth under 64 makes the offset negative ((depth - 64) x value / 63),
    // which the parameter's 0-127 clamp then catches at the bottom.  Stored in
    // an unsigned byte the same offset is 256 - value and clamps at the top.
    // Feedback 0: the clamped-down and clamped-up cases are far apart -- the
    // empty loop against the +98 % regenerative one.
    "gs_efx_tp_fb0_neg.mid": file(efxCase(TRIPLE, negativeControl(1, T_FEEDBACK, 0))),
    "gs_efx_tq_fb0_neg.mid": file(efxCase(QUAD, negativeControl(1, Q_FEEDBACK, 0))),
    "gs_efx_tc_fb0_neg.mid": file(efxCase(TCTRL, negativeControl(2, C_FEEDBACK, 0))),
    // Feedback 127: here the offset only moves the parameter, so the two differ
    // without either clamping -- winding down against a pinned 127.
    "gs_efx_tp_fb127_neg.mid": file(efxCase(TRIPLE, negativeControl(1, T_FEEDBACK, 127))),
    "gs_efx_tq_fb127_neg.mid": file(efxCase(QUAD, negativeControl(1, Q_FEEDBACK, 127))),
    "gs_efx_tc_fb127_neg.mid": file(efxCase(TCTRL, negativeControl(2, C_FEEDBACK, 127))),
    // The static references for those: a depth of 64 is a zero offset, so a
    // control wired at that depth reads as if the controller were at 0.
    "gs_efx_tp_fb0_off.mid": file(efxCase(TRIPLE, [
        efxParam(at, T_FEEDBACK, 0),
        efxControlSource(at + 1, 1, CC_A), efxControlDepth(at + 2, 1, 64),
        ...ramp(CC_A, TPQ, 0, 127)
    ])),
    "gs_efx_tq_fb0_off.mid": file(efxCase(QUAD, [
        efxParam(at, Q_FEEDBACK, 0),
        efxControlSource(at + 1, 1, CC_A), efxControlDepth(at + 2, 1, 64),
        ...ramp(CC_A, TPQ, 0, 127)
    ])),
    "gs_efx_tc_fb0_off.mid": file(efxCase(TCTRL, [
        efxParam(at, C_FEEDBACK, 0),
        efxControlSource(at + 1, 2, CC_A), efxControlDepth(at + 2, 2, 64),
        ...ramp(CC_A, TPQ, 0, 127)
    ]))
};

const outDir = path.resolve(
    process.argv[2] ?? path.join(path.dirname(fileURLToPath(import.meta.url)), "efx_tap")
);
await fs.mkdir(outDir, { recursive: true });
for (const [name, bytes] of Object.entries(files)) {
    await fs.writeFile(path.join(outDir, name), bytes);
    console.log(`${name} -> ${path.join(outDir, name)}`);
}
