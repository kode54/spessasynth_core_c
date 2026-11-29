#!/usr/bin/env node
/**
 * GS Compressor (01 30) and Limiter (01 31) reproducers.
 *
 * Like the drive and spectrum families, these types are absent from the JS
 * engine's legacy insertion list, so the SNR gate cannot speak for them: the JS
 * side renders every file here as thru.  Engagement is proven on the C side
 * alone — render each file with build/ss_render_c and check that the md5s group
 * exactly where the mechanisms predict (a rejected post-gain or ratio index
 * bit-identical to the base, a swept threshold audibly different, a control
 * source separating only once it is assigned).
 *
 * The control sources use the unused CCs 21 and 22 rather than 7 or 10, so the
 * "off" member of a pair is bit-identical to the base file: nothing but the
 * EFX control path can move.
 *
 *   node make_efx_dyn_repro.mjs [outdir]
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

/** Loud sustained chords: the detector needs a hot, steady input to close the
 *  gain, and the fade-in from the initial gain needs a few seconds. */
function phrase(startTick = TPQ) {
    const events = [];
    for (const [index, note] of [45, 52, 57, 64, 69, 76].entries()) {
        const at = startTick + index * (TPQ / 4);
        events.push(noteOn(at, CH, note, 127));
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

const COMPRESSOR = 0x0130;
const LIMITER = 0x0131;
const THRU = 0x0000;

// EFX parameter numbers are DT1 a3 0x03..0x16 (parameter 1..20).
const P_SUSTAIN = 0x03; // Compressor 1: recovery rate (0.09 to 2.25 per second)
const P_MAKEUP = 0x04; // Compressor 2: makeup gain / detector gain (1/256 to 4)
const P_POST = 0x05; // Compressor 3: post gain index 0-3 (limit 3)
const P_THRESHOLD = 0x03; // Limiter 1: threshold (0 = the most sensitive)
const P_RATIO = 0x04; // Limiter 2: ratio index 0-3 (limit 3)
const P_RELEASE = 0x05; // Limiter 3: release (63 ms to 4.1 s)
const P_POST_L = 0x06; // Limiter 4: post gain index 0-3 (limit 3)
const P_LOW_GAIN = 0x13; // both 17: low shelf gain (0x40 = 0 dB)
const P_HIGH_GAIN = 0x14; // both 18: high shelf gain
const P_PAN = 0x15; // both 19: pan
const P_LEVEL = 0x16; // both 20: output level

const CC_PAN = 21; // unused as a channel controller: only the EFX control sees it
const CC_LEVEL = 22;

function file(events) {
    return buildFile([tempo(120), gsModeOn(0), program(TPQ / 4, CH, 25), ...events]);
}

/** Assign, select the type, then the parameter traffic and the phrase. */
function efxCase(type, setup) {
    return [efxAssign(TPQ / 2), efxType(TPQ / 2 + 1, type), ...setup, ...phrase()];
}

const at = TPQ / 2 + 2;

/** EFX control source 1 -> pan (param 19) and source 2 -> level (param 20).
 *  Depth 127 only ever adds (offsets 0..127), so the modulated parameter is
 *  pulled down to 0x20 in both members: without the source it stays put, with
 *  it the ramp climbs. */
function controlPair(type, setup) {
    return file(efxCase(type, [efxParam(at, P_PAN, 0x20), ...setup, ...ramp(CC_PAN, TPQ, 0, 127)]));
}
function controlLevelPair(type, setup) {
    return file(efxCase(type, [efxParam(at, P_LEVEL, 0x20), ...setup, ...ramp(CC_LEVEL, TPQ, 0, 127)]));
}

const files = {
    // Fallback reference: the JS engine renders every file below as this.
    "gs_efx_dy_thru.mid": file(efxCase(THRU, [])),

    // ── Compressor ─────────────────────────────────────────────────────────
    // Defaults: sustain 0x48, makeup 0x64, post gain 0, EQ 0x40/0x40, pan 0x40, level 0x68.
    "gs_efx_cp_base.mid": file(efxCase(COMPRESSOR, [])),
    // Recovery: 0 is the full gain in 11 s (a long fade-in), 127 in 0.44 s.
    "gs_efx_cp_sustain0.mid": file(efxCase(COMPRESSOR, [efxParam(at, P_SUSTAIN, 0)])),
    "gs_efx_cp_sustain127.mid": file(efxCase(COMPRESSOR, [efxParam(at, P_SUSTAIN, 127)])),
    // Makeup gain 1/256 (the knee far below the ceiling) and 4.
    "gs_efx_cp_makeup0.mid": file(efxCase(COMPRESSOR, [efxParam(at, P_MAKEUP, 0)])),
    "gs_efx_cp_makeup127.mid": file(efxCase(COMPRESSOR, [efxParam(at, P_MAKEUP, 127)])),
    // Post gain +6 and +18 dB.
    "gs_efx_cp_post1.mid": file(efxCase(COMPRESSOR, [efxParam(at, P_POST, 1)])),
    "gs_efx_cp_post3.mid": file(efxCase(COMPRESSOR, [efxParam(at, P_POST, 3)])),
    // Post gain above the limit 3 is ignored: both must be bit-identical to cp_base.
    "gs_efx_cp_post_reject4.mid": file(efxCase(COMPRESSOR, [efxParam(at, P_POST, 4)])),
    "gs_efx_cp_post_reject127.mid": file(efxCase(COMPRESSOR, [efxParam(at, P_POST, 127)])),
    // The EQ shelves hard down and hard up.
    "gs_efx_cp_lowdown.mid": file(efxCase(COMPRESSOR, [efxParam(at, P_LOW_GAIN, 0)])),
    "gs_efx_cp_highup.mid": file(efxCase(COMPRESSOR, [efxParam(at, P_HIGH_GAIN, 127)])),
    // Hard pan left, output level 0.
    "gs_efx_cp_pan_left.mid": file(efxCase(COMPRESSOR, [efxParam(at, P_PAN, 0)])),
    "gs_efx_cp_mute.mid": file(efxCase(COMPRESSOR, [efxParam(at, P_LEVEL, 0)])),
    // EFX control source 1 -> pan, source 2 -> level.
    "gs_efx_cp_cc_pan_on.mid": controlPair(COMPRESSOR, [
        efxControlSource(at + 1, 1, CC_PAN),
        efxControlDepth(at + 2, 1, 127)
    ]),
    "gs_efx_cp_cc_pan_off.mid": controlPair(COMPRESSOR, []),
    "gs_efx_cp_cc_level_on.mid": controlLevelPair(COMPRESSOR, [
        efxControlSource(at + 1, 2, CC_LEVEL),
        efxControlDepth(at + 2, 2, 127)
    ]),
    "gs_efx_cp_cc_level_off.mid": controlLevelPair(COMPRESSOR, []),

    // ── Limiter ────────────────────────────────────────────────────────────
    // Defaults: threshold 0x55, ratio 3 (100:1), release 0x10, post gain 0.
    "gs_efx_lt_base.mid": file(efxCase(LIMITER, [])),
    // Threshold 0 is the highest detector gain (4, the most limiting); 127 is
    // the lowest (1/256, effectively no limiting).
    "gs_efx_lt_thr0.mid": file(efxCase(LIMITER, [efxParam(at, P_THRESHOLD, 0)])),
    "gs_efx_lt_thr127.mid": file(efxCase(LIMITER, [efxParam(at, P_THRESHOLD, 127)])),
    // The threshold is a gradient, not a switch: between the two ends the
    // detector trips at different points of the fade-in.
    "gs_efx_lt_thr24.mid": file(efxCase(LIMITER, [efxParam(at, P_THRESHOLD, 24)])),
    "gs_efx_lt_thr48.mid": file(efxCase(LIMITER, [efxParam(at, P_THRESHOLD, 48)])),
    "gs_efx_lt_thr72.mid": file(efxCase(LIMITER, [efxParam(at, P_THRESHOLD, 72)])),
    "gs_efx_lt_thr96.mid": file(efxCase(LIMITER, [efxParam(at, P_THRESHOLD, 96)])),
    "gs_efx_lt_thr112.mid": file(efxCase(LIMITER, [efxParam(at, P_THRESHOLD, 112)])),
    // Ratio indices 1.5:1, 2:1, 4:1 (the default is 100:1).
    "gs_efx_lt_ratio0.mid": file(efxCase(LIMITER, [efxParam(at, P_RATIO, 0)])),
    "gs_efx_lt_ratio1.mid": file(efxCase(LIMITER, [efxParam(at, P_RATIO, 1)])),
    "gs_efx_lt_ratio2.mid": file(efxCase(LIMITER, [efxParam(at, P_RATIO, 2)])),
    // Ratio above the limit 3 is ignored: both must be bit-identical to lt_base.
    "gs_efx_lt_ratio_reject4.mid": file(efxCase(LIMITER, [efxParam(at, P_RATIO, 4)])),
    "gs_efx_lt_ratio_reject127.mid": file(efxCase(LIMITER, [efxParam(at, P_RATIO, 127)])),
    // Release: 63 ms and 4.1 s.
    "gs_efx_lt_release0.mid": file(efxCase(LIMITER, [efxParam(at, P_RELEASE, 0)])),
    "gs_efx_lt_release127.mid": file(efxCase(LIMITER, [efxParam(at, P_RELEASE, 127)])),
    // Post gain +18 dB.
    "gs_efx_lt_post3.mid": file(efxCase(LIMITER, [efxParam(at, P_POST_L, 3)])),
    // Hard pan left, output level 0.
    "gs_efx_lt_pan_left.mid": file(efxCase(LIMITER, [efxParam(at, P_PAN, 0)])),
    "gs_efx_lt_mute.mid": file(efxCase(LIMITER, [efxParam(at, P_LEVEL, 0)])),
    // EFX control source 1 -> pan, source 2 -> level.
    "gs_efx_lt_cc_pan_on.mid": controlPair(LIMITER, [
        efxControlSource(at + 1, 1, CC_PAN),
        efxControlDepth(at + 2, 1, 127)
    ]),
    "gs_efx_lt_cc_pan_off.mid": controlPair(LIMITER, []),
    "gs_efx_lt_cc_level_on.mid": controlLevelPair(LIMITER, [
        efxControlSource(at + 1, 2, CC_LEVEL),
        efxControlDepth(at + 2, 2, 127)
    ]),
    "gs_efx_lt_cc_level_off.mid": controlLevelPair(LIMITER, [])
};

const outDir = path.resolve(
    process.argv[2] ?? path.join(path.dirname(fileURLToPath(import.meta.url)), "efx_dyn")
);
await fs.mkdir(outDir, { recursive: true });
for (const [name, bytes] of Object.entries(files)) {
    await fs.writeFile(path.join(outDir, name), bytes);
    console.log(`${name} -> ${path.join(outDir, name)}`);
}
