#!/usr/bin/env node
/**
 * GS St. Chorus (01 42), St. Flanger (01 23) and Step Flanger (01 24) reproducers.
 *
 * Like the drive, spectrum and dynamics families, these types are absent from
 * the JS engine's legacy insertion list, so the SNR gate cannot speak for them:
 * the JS side renders every file here as thru.  Engagement is proven on the C
 * side alone — render each file with build/ss_render_c and check that the md5s
 * group exactly where the mechanisms predict (a filter type above the limit 2
 * bit-identical to the base, the chorus ignoring the feedback parameter, a
 * balance of 0 dropping the wet side entirely, a control source separating only
 * once it is assigned).
 *
 * The control sources use the unused CCs 21 and 22 rather than 7 or 10, so the
 * "off" member of a pair differs from the "on" member only through the EFX
 * control path.
 *
 *   node make_efx_chorus_repro.mjs [outdir]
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

/** A sustained pad: the swing of a chorus shows on a steady input, and the
 *  pre delay and feedback of the flangers need seconds to settle. */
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

const CHORUS = 0x0142;
const FLANGER = 0x0123;
const STEP = 0x0124;
const THRU = 0x0000;

// EFX parameter numbers are DT1 a3 0x03..0x16 (parameter 1..20).
const C_TYPE = 0x03; // Chorus/Flanger 1: filter type (off, LPF, HPF; limit 2)
const C_CUT = 0x04; // 2: cutoff (Cut column)
const C_PRE = 0x05; // 3: pre delay (PreDly column)
const C_RATE = 0x06; // 4: rate (Rate1 column)
const C_DEPTH = 0x07; // 5: depth
const C_FEED = 0x08; // 6: feedback (flanger only)
const C_PHASE = 0x09; // 7: phase offset of the right read
const C_BAL = 0x12; // 16: dry/wet balance
const C_LOW = 0x13; // 17: low shelf gain
const C_HIGH = 0x14; // 18: high shelf gain
const C_LEVEL = 0x16; // 20: output level

// Step Flanger renumbers its parameters: 1 pre delay, 2 rate, 3 depth,
// 4 feedback, 5 phase, 6 step rate.
const S_PRE = 0x03;
const S_RATE = 0x04;
const S_DEPTH = 0x05;
const S_FEED = 0x06;
const S_PHASE = 0x07;
const S_STEP = 0x08;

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
    "gs_efx_ch_thru.mid": file(efxCase(THRU, [])),

    // ── St. Chorus (01 42) ─────────────────────────────────────────────────
    // Defaults: filter off, cutoff 0, pre delay 0x0a, rate 0x08, depth 0x6f,
    // phase 0x5a, balance 0x40, EQ 0x40/0x40, level 0x68.
    "gs_efx_sc_base.mid": file(efxCase(CHORUS, [])),
    // The tone filter off is one more 127/128; LPF and HPF at a low and a high
    // corner move both the corner and the zero the rounded pole implies.
    "gs_efx_sc_lpf_low.mid": file(efxCase(CHORUS, [efxParam(at, C_TYPE, 1), efxParam(at, C_CUT, 0x0a)])),
    "gs_efx_sc_lpf_high.mid": file(efxCase(CHORUS, [efxParam(at, C_TYPE, 1), efxParam(at, C_CUT, 0x7f)])),
    "gs_efx_sc_hpf_low.mid": file(efxCase(CHORUS, [efxParam(at, C_TYPE, 2), efxParam(at, C_CUT, 0x0a)])),
    // Above the limit 2 the type is ignored: both bit-identical to sc_base.
    "gs_efx_sc_type_reject3.mid": file(efxCase(CHORUS, [efxParam(at, C_TYPE, 3), efxParam(at, C_CUT, 0x7f)])),
    "gs_efx_sc_type_reject127.mid": file(efxCase(CHORUS, [efxParam(at, C_TYPE, 127), efxParam(at, C_CUT, 0x7f)])),
    // Pre delay 0 (the swing alone) and 127 (about 100 ms, beyond the longest
    // read the line is sized for).
    "gs_efx_sc_pre0.mid": file(efxCase(CHORUS, [efxParam(at, C_PRE, 0)])),
    "gs_efx_sc_pre127.mid": file(efxCase(CHORUS, [efxParam(at, C_PRE, 127)])),
    // Depth 0 leaves a static all-pass comb; 127 swings ~12 ms.
    "gs_efx_sc_depth0.mid": file(efxCase(CHORUS, [efxParam(at, C_DEPTH, 0)])),
    "gs_efx_sc_depth127.mid": file(efxCase(CHORUS, [efxParam(at, C_DEPTH, 127)])),
    // Rate 0.05 Hz (a nearly static sweep) and 10 Hz.
    "gs_efx_sc_rate0.mid": file(efxCase(CHORUS, [efxParam(at, C_RATE, 0)])),
    "gs_efx_sc_rate127.mid": file(efxCase(CHORUS, [efxParam(at, C_RATE, 127)])),
    // The right read in phase (both lines move together) and 180 degrees.
    "gs_efx_sc_phase0.mid": file(efxCase(CHORUS, [efxParam(at, C_PHASE, 0)])),
    "gs_efx_sc_phase127.mid": file(efxCase(CHORUS, [efxParam(at, C_PHASE, 127)])),
    // Balance 0: the wet read is silent from 14 down (dry + EQ only); 127: no dry.
    "gs_efx_sc_dry.mid": file(efxCase(CHORUS, [efxParam(at, C_BAL, 0)])),
    "gs_efx_sc_wet.mid": file(efxCase(CHORUS, [efxParam(at, C_BAL, 127)])),
    // Level 0: the whole effect, dry included, is silent.
    "gs_efx_sc_mute.mid": file(efxCase(CHORUS, [efxParam(at, C_LEVEL, 0)])),
    // The chorus has no feedback path: setting it must change nothing.
    "gs_efx_sc_feed_ignore.mid": file(efxCase(CHORUS, [efxParam(at, C_FEED, 0x68)])),
    // EFX control source 1 -> rate (param 4), source 2 -> balance (param 16).
    "gs_efx_sc_cc_on.mid": controlPair(CHORUS, C_RATE, C_BAL, [
        efxControlSource(at + 1, 1, CC_RATE),
        efxControlDepth(at + 2, 1, 127),
        efxControlSource(at + 3, 2, CC_BAL),
        efxControlDepth(at + 4, 2, 127)
    ]),
    "gs_efx_sc_cc_off.mid": controlPair(CHORUS, C_RATE, C_BAL, []),

    // ── St. Flanger (01 23) ────────────────────────────────────────────────
    // Defaults: pre delay 0x10, rate 0x0b, depth 0x18, feedback 0x68, phase
    // 0x5a, balance 0x40, level 0x68.
    "gs_efx_sf_base.mid": file(efxCase(FLANGER, [])),
    // Feedback: the default is 80 %, 0 opens the loop, 127 is the 98 % ceiling.
    "gs_efx_sf_feed0.mid": file(efxCase(FLANGER, [efxParam(at, C_FEED, 0)])),
    "gs_efx_sf_feed127.mid": file(efxCase(FLANGER, [efxParam(at, C_FEED, 127)])),
    // Negative feedback (below 64) is a different loop phase.
    "gs_efx_sf_feed_neg.mid": file(efxCase(FLANGER, [efxParam(at, C_FEED, 0x20)])),
    // Pre delay 127 and depth 0 (a static resonator instead of a sweep).
    "gs_efx_sf_pre127.mid": file(efxCase(FLANGER, [efxParam(at, C_PRE, 127)])),
    "gs_efx_sf_depth0.mid": file(efxCase(FLANGER, [efxParam(at, C_DEPTH, 0)])),
    // The flanger squares its LFO triangle: at rate 127 the sweep becomes a
    // fast sawtooth-like ramp rather than a smooth 0.24 Hz curve.
    "gs_efx_sf_rate127.mid": file(efxCase(FLANGER, [efxParam(at, C_RATE, 127)])),
    // The flanger takes its balance raw (not control-scaled), dry only.
    "gs_efx_sf_dry.mid": file(efxCase(FLANGER, [efxParam(at, C_BAL, 0)])),
    "gs_efx_sf_mute.mid": file(efxCase(FLANGER, [efxParam(at, C_LEVEL, 0)])),
    // The tone filter is shared with the chorus: LPF at a low corner.
    "gs_efx_sf_lpf_low.mid": file(efxCase(FLANGER, [efxParam(at, C_TYPE, 1), efxParam(at, C_CUT, 0x0a)])),
    // EFX control source 1 -> rate (param 4), source 2 -> feedback (param 6).
    "gs_efx_sf_cc_on.mid": controlPair(FLANGER, C_RATE, C_FEED, [
        efxControlSource(at + 1, 1, CC_RATE),
        efxControlDepth(at + 2, 1, 127),
        efxControlSource(at + 3, 2, CC_BAL),
        efxControlDepth(at + 4, 2, 127)
    ]),
    "gs_efx_sf_cc_off.mid": controlPair(FLANGER, C_RATE, C_FEED, []),

    // ── Step Flanger (01 24) ───────────────────────────────────────────────
    // Defaults: pre delay 0x0a, rate 0x05, depth 0x5f, feedback 0x4f, phase
    // 0x5a, step rate 0x36, balance 0x40, level 0x60.
    "gs_efx_st_base.mid": file(efxCase(STEP, [])),
    // Step rate 0.05 Hz holds one phase for the whole pad; 127 gives 20 steps
    // per second.
    "gs_efx_st_step0.mid": file(efxCase(STEP, [efxParam(at, S_STEP, 0)])),
    "gs_efx_st_step127.mid": file(efxCase(STEP, [efxParam(at, S_STEP, 127)])),
    // LFO rate 127: the phase the step clock samples sweeps fast.
    "gs_efx_st_rate127.mid": file(efxCase(STEP, [efxParam(at, S_RATE, 127)])),
    // Depth 0 stops the read moving; pre delay 127 pushes it past 100 ms.
    "gs_efx_st_depth0.mid": file(efxCase(STEP, [efxParam(at, S_DEPTH, 0)])),
    "gs_efx_st_pre127.mid": file(efxCase(STEP, [efxParam(at, S_PRE, 127)])),
    // Feedback 0 and 127 (the loop of the flanger without a tone filter).
    "gs_efx_st_feed0.mid": file(efxCase(STEP, [efxParam(at, S_FEED, 0)])),
    "gs_efx_st_feed127.mid": file(efxCase(STEP, [efxParam(at, S_FEED, 127)])),
    "gs_efx_st_mute.mid": file(efxCase(STEP, [efxParam(at, C_LEVEL, 0)])),
    // EFX control source 1 -> feedback (param 4), source 2 -> step rate (param 6).
    "gs_efx_st_cc_on.mid": controlPair(STEP, S_FEED, S_STEP, [
        efxControlSource(at + 1, 1, CC_RATE),
        efxControlDepth(at + 2, 1, 127),
        efxControlSource(at + 3, 2, CC_BAL),
        efxControlDepth(at + 4, 2, 127)
    ]),
    "gs_efx_st_cc_off.mid": controlPair(STEP, S_FEED, S_STEP, [])
};

const outDir = path.resolve(
    process.argv[2] ?? path.join(path.dirname(fileURLToPath(import.meta.url)), "efx_chorus")
);
await fs.mkdir(outDir, { recursive: true });
for (const [name, bytes] of Object.entries(files)) {
    await fs.writeFile(path.join(outDir, name), bytes);
    console.log(`${name} -> ${path.join(outDir, name)}`);
}
