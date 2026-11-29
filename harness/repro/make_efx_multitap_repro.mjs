#!/usr/bin/env node
/**
 * GS Hexa Chorus (01 40), Tremolo Chorus (01 41) and Space D (01 43) reproducers.
 *
 * Like the drive, spectrum, dynamics and stereo chorus batches, these types
 * are absent from the JS engine's legacy insertion list, so the SNR gate
 * cannot speak for them: the JS side renders every file here as thru.
 * Engagement is proven on the C side alone — render each file with
 * build/ss_render_c and check that the md5s group exactly where the mechanisms
 * predict (a parameter outside its limit or minimum bit-identical to the base,
 * a tremolo phase that only counts once the tremolo has depth, a balance of 0
 * dropping the wet side, a control source separating only once it is assigned).
 *
 * The control sources use the unused CCs 21 and 22 rather than 7 or 10, so the
 * "off" member of a pair differs from the "on" member only through the EFX
 * control path.
 *
 *   node make_efx_multitap_repro.mjs [outdir]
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

/** A sustained pad: six taps on one line and a cascaded chorus need a steady
 *  input and seconds for the sweeps to settle. */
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

const HEXA = 0x0140;
const TREMOLO = 0x0141;
const SPACE = 0x0143;
const THRU = 0x0000;

// Hexa Chorus: 1 pre delay, 2 rate, 3 depth, 4 pre delay deviation (limit 20),
// 5 depth deviation (44-84), 6 pan deviation (limit 20).
const H_PRE = 0x03;
const H_RATE = 0x04;
const H_DEPTH = 0x05;
const H_PRE_DEV = 0x06;
const H_DEPTH_DEV = 0x07;
const H_PAN_DEV = 0x08;

// Tremolo Chorus: 1 pre delay, 2 chorus rate, 3 chorus depth, 4 tremolo phase,
// 5 tremolo rate, 6 tremolo depth.
const T_PRE = 0x03;
const T_CHORUS_RATE = 0x04;
const T_CHORUS_DEPTH = 0x05;
const T_PHASE = 0x06;
const T_RATE = 0x07;
const T_DEPTH = 0x08;

// Space D: 1 pre delay, 2 rate, 3 depth, 4 phase.
const D_PRE = 0x03;
const D_RATE = 0x04;
const D_DEPTH = 0x05;
const D_PHASE = 0x06;

// All three end with 16 balance, 17 low gain, 18 high gain, 20 level.
const C_BAL = 0x12;
const C_LOW = 0x13;
const C_HIGH = 0x14;
const C_LEVEL = 0x16;

const CC_RATE = 21; // unused as a channel controller: only the EFX control sees it
const CC_BAL = 22;

function file(events) {
    return buildFile([tempo(120), gsModeOn(0), program(TPQ / 4, CH, 80), ...events]);
}

/** Assign, select the type, then the parameter traffic and the phrase. */
function efxCase(type, setup) {
    return [efxAssign(TPQ / 2), efxType(TPQ / 2 + 1, type), ...setup, ...phrase()];
}

const at = TPQ / 2 + 2;

/** Control source 1 modulates a parameter (pulled down to 0x20 in both members
 *  so the ramp has somewhere to climb) and source 2 modulates another. */
function controlPair(type, param1, param2, setup) {
    return file(efxCase(type, [
        efxParam(at, param1, 0x20),
        efxParam(at, param2, 0x20),
        ...setup,
        ...ramp(CC_RATE, TPQ, 0, 127),
        ...ramp(CC_BAL, TPQ, 0, 127)
    ]));
}

const files = {
    // Fallback reference: the JS engine renders every file below as this.
    "gs_efx_mt_thru.mid": file(efxCase(THRU, [])),

    // ── Hexa Chorus (01 40) ────────────────────────────────────────────────
    // Defaults: pre delay 0x18, rate 0x08, depth 0x7f, pre delay deviation 5,
    // depth deviation 0x42, pan deviation 0x10, balance 0x40, EQ 0x40/0x40,
    // level 0x70.
    "gs_efx_hx_base.mid": file(efxCase(HEXA, [])),
    // Limit 20 on the pre delay deviation: 21 and 127 are both ignored, so
    // these two are bit-identical to hx_base; 20 is accepted.
    "gs_efx_hx_pre_dev21.mid": file(efxCase(HEXA, [efxParam(at, H_PRE_DEV, 21)])),
    "gs_efx_hx_pre_dev127.mid": file(efxCase(HEXA, [efxParam(at, H_PRE_DEV, 127)])),
    "gs_efx_hx_pre_dev20.mid": file(efxCase(HEXA, [efxParam(at, H_PRE_DEV, 20)])),
    // The depth deviation spans 44-84 (-20 to +20): 43 and 85 are ignored
    // (bit-identical to the base, whose 0x42 sits mid-range), 44 and 84 are
    // the ends of the spread.
    "gs_efx_hx_depth_dev43.mid": file(efxCase(HEXA, [efxParam(at, H_DEPTH_DEV, 43)])),
    "gs_efx_hx_depth_dev85.mid": file(efxCase(HEXA, [efxParam(at, H_DEPTH_DEV, 85)])),
    "gs_efx_hx_depth_dev44.mid": file(efxCase(HEXA, [efxParam(at, H_DEPTH_DEV, 44)])),
    "gs_efx_hx_depth_dev84.mid": file(efxCase(HEXA, [efxParam(at, H_DEPTH_DEV, 84)])),
    // The base depth 0x7f clamps every tap at 127, so an upward deviation is
    // inert there: hx_depth_dev84 matching the base only proves 84 was
    // accepted.  At depth 0x40 the same trio speaks — 85 is ignored
    // (bit-identical to hx_depth_mid), 84 moves the taps.
    "gs_efx_hx_depth_mid.mid": file(efxCase(HEXA, [efxParam(at, H_DEPTH, 0x40)])),
    "gs_efx_hx_depth_mid_dev84.mid": file(efxCase(HEXA, [
        efxParam(at, H_DEPTH, 0x40), efxParam(at, H_DEPTH_DEV, 84)
    ])),
    "gs_efx_hx_depth_mid_dev85.mid": file(efxCase(HEXA, [
        efxParam(at, H_DEPTH, 0x40), efxParam(at, H_DEPTH_DEV, 85)
    ])),
    // Limit 20 on the pan deviation as well: 21 ignores, 20 spreads the six
    // taps to 0.249 / 0.251 at the outer pair.
    "gs_efx_hx_pan_dev21.mid": file(efxCase(HEXA, [efxParam(at, H_PAN_DEV, 21)])),
    "gs_efx_hx_pan_dev0.mid": file(efxCase(HEXA, [efxParam(at, H_PAN_DEV, 0)])),
    // Depth 0 stops every read moving: a static comb of six taps.
    "gs_efx_hx_depth0.mid": file(efxCase(HEXA, [efxParam(at, H_DEPTH, 0)])),
    // Rate 0.05 Hz against 10 Hz.
    "gs_efx_hx_rate0.mid": file(efxCase(HEXA, [efxParam(at, H_RATE, 0)])),
    "gs_efx_hx_rate127.mid": file(efxCase(HEXA, [efxParam(at, H_RATE, 127)])),
    // Pre delay 0 (the taps pile up at the swing only) and 127 (about 100 ms,
    // plus 5 x 20 ms of deviation on the last tap).
    "gs_efx_hx_pre0.mid": file(efxCase(HEXA, [efxParam(at, H_PRE, 0)])),
    "gs_efx_hx_pre127.mid": file(efxCase(HEXA, [efxParam(at, H_PRE, 127)])),
    // Balance 0: the wet taps are silent from 14 down (dry + EQ only); 127:
    // no dry, only the six panned taps.
    "gs_efx_hx_dry.mid": file(efxCase(HEXA, [efxParam(at, C_BAL, 0)])),
    "gs_efx_hx_wet.mid": file(efxCase(HEXA, [efxParam(at, C_BAL, 127)])),
    // Level 0: the whole effect, dry included, is silent.
    "gs_efx_hx_mute.mid": file(efxCase(HEXA, [efxParam(at, C_LEVEL, 0)])),
    // EFX control source 1 -> rate (param 2), source 2 -> balance (param 16).
    "gs_efx_hx_cc_on.mid": controlPair(HEXA, H_RATE, C_BAL, [
        efxControlSource(at + 1, 1, CC_RATE),
        efxControlDepth(at + 2, 1, 127),
        efxControlSource(at + 3, 2, CC_BAL),
        efxControlDepth(at + 4, 2, 127)
    ]),
    "gs_efx_hx_cc_off.mid": controlPair(HEXA, H_RATE, C_BAL, []),

    // ── Tremolo Chorus (01 41) ─────────────────────────────────────────────
    // Defaults: pre delay 0x10, chorus rate 0x08, chorus depth 0x28, tremolo
    // phase 0x28, tremolo rate 0x3c, tremolo depth 0x60, balance 0x7f,
    // EQ 0x40/0x40, level 0x7f.
    "gs_efx_tc_base.mid": file(efxCase(TREMOLO, [])),
    // Tremolo depth 0 leaves the constant remainder only (63/64), so the
    // tremolo phase has nothing to move: with depth 0, phase 0 and phase 127
    // are bit-identical.  With depth 0x60 the same pair separates.
    "gs_efx_tc_depth0.mid": file(efxCase(TREMOLO, [efxParam(at, T_DEPTH, 0)])),
    "gs_efx_tc_depth0_phase0.mid": file(efxCase(TREMOLO, [
        efxParam(at, T_DEPTH, 0), efxParam(at, T_PHASE, 0)
    ])),
    "gs_efx_tc_phase127.mid": file(efxCase(TREMOLO, [efxParam(at, T_PHASE, 127)])),
    "gs_efx_tc_phase0.mid": file(efxCase(TREMOLO, [efxParam(at, T_PHASE, 0)])),
    // Tremolo rate 0.05 Hz (a nearly static gain) against its top rate.
    "gs_efx_tc_rate0.mid": file(efxCase(TREMOLO, [efxParam(at, T_RATE, 0)])),
    "gs_efx_tc_rate127.mid": file(efxCase(TREMOLO, [efxParam(at, T_RATE, 127)])),
    // Chorus depth 0: the three reads stop moving, leaving static cascaded
    // combs; chorus rate 0.05 Hz keeps the sweep nearly still.
    "gs_efx_tc_chorus_depth0.mid": file(efxCase(TREMOLO, [efxParam(at, T_CHORUS_DEPTH, 0)])),
    "gs_efx_tc_chorus_rate0.mid": file(efxCase(TREMOLO, [efxParam(at, T_CHORUS_RATE, 0)])),
    "gs_efx_tc_chorus_rate127.mid": file(efxCase(TREMOLO, [efxParam(at, T_CHORUS_RATE, 127)])),
    // Pre delay 0 and 127 (about 100 ms on the first line).
    "gs_efx_tc_pre0.mid": file(efxCase(TREMOLO, [efxParam(at, T_PRE, 0)])),
    "gs_efx_tc_pre127.mid": file(efxCase(TREMOLO, [efxParam(at, T_PRE, 127)])),
    // The default balance is already 0x7f: 0 drops the cascaded taps, 0x0f is
    // still inside the wet-silent range.
    "gs_efx_tc_dry.mid": file(efxCase(TREMOLO, [efxParam(at, C_BAL, 0)])),
    "gs_efx_tc_bal14.mid": file(efxCase(TREMOLO, [efxParam(at, C_BAL, 14)])),
    // Level 0: the whole effect is silent.
    "gs_efx_tc_mute.mid": file(efxCase(TREMOLO, [efxParam(at, C_LEVEL, 0)])),
    // EFX control source 1 -> tremolo rate (param 5), source 2 -> balance.
    "gs_efx_tc_cc_on.mid": controlPair(TREMOLO, T_RATE, C_BAL, [
        efxControlSource(at + 1, 1, CC_RATE),
        efxControlDepth(at + 2, 1, 127),
        efxControlSource(at + 3, 2, CC_BAL),
        efxControlDepth(at + 4, 2, 127)
    ]),
    "gs_efx_tc_cc_off.mid": controlPair(TREMOLO, T_RATE, C_BAL, []),

    // ── Space D (01 43) ────────────────────────────────────────────────────
    // Defaults: pre delay 0x20, rate 0x08, depth 0x7f, phase 0x5a, balance
    // 0x40, EQ 0x40/0x40, level 0x60.
    "gs_efx_sd_base.mid": file(efxCase(SPACE, [])),
    // The wet is the difference of the two lines: with both lines in phase
    // (phase 0) a centred input mostly cancels; 127 is the same 180 degrees as
    // the 0x5a default, so those two are bit-identical.
    "gs_efx_sd_phase0.mid": file(efxCase(SPACE, [efxParam(at, D_PHASE, 0)])),
    "gs_efx_sd_phase127.mid": file(efxCase(SPACE, [efxParam(at, D_PHASE, 127)])),
    // Depth 0: no swing, so the difference is the fixed quarter-sample offset.
    "gs_efx_sd_depth0.mid": file(efxCase(SPACE, [efxParam(at, D_DEPTH, 0)])),
    "gs_efx_sd_depth127.mid": file(efxCase(SPACE, [efxParam(at, D_DEPTH, 127)])),
    // Rate 0.05 Hz against 10 Hz.
    "gs_efx_sd_rate0.mid": file(efxCase(SPACE, [efxParam(at, D_RATE, 0)])),
    "gs_efx_sd_rate127.mid": file(efxCase(SPACE, [efxParam(at, D_RATE, 127)])),
    // Pre delay 0 and 127 (about 100 ms, half a ms more on the right line).
    "gs_efx_sd_pre0.mid": file(efxCase(SPACE, [efxParam(at, D_PRE, 0)])),
    "gs_efx_sd_pre127.mid": file(efxCase(SPACE, [efxParam(at, D_PRE, 127)])),
    // Balance 0: dry + EQ only; 127: the difference of the lines alone.
    "gs_efx_sd_dry.mid": file(efxCase(SPACE, [efxParam(at, C_BAL, 0)])),
    "gs_efx_sd_wet.mid": file(efxCase(SPACE, [efxParam(at, C_BAL, 127)])),
    // Level 0: the whole effect, dry included, is silent.
    "gs_efx_sd_mute.mid": file(efxCase(SPACE, [efxParam(at, C_LEVEL, 0)])),
    // EFX control source 1 -> rate (param 2), source 2 -> balance (param 16).
    "gs_efx_sd_cc_on.mid": controlPair(SPACE, D_RATE, C_BAL, [
        efxControlSource(at + 1, 1, CC_RATE),
        efxControlDepth(at + 2, 1, 127),
        efxControlSource(at + 3, 2, CC_BAL),
        efxControlDepth(at + 4, 2, 127)
    ]),
    "gs_efx_sd_cc_off.mid": controlPair(SPACE, D_RATE, C_BAL, [])
};

const outDir = path.resolve(
    process.argv[2] ?? path.join(path.dirname(fileURLToPath(import.meta.url)), "efx_multitap")
);
await fs.mkdir(outDir, { recursive: true });
for (const [name, bytes] of Object.entries(files)) {
    await fs.writeFile(path.join(outDir, name), bytes);
    console.log(`${name} -> ${path.join(outDir, name)}`);
}
