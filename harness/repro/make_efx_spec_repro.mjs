#!/usr/bin/env node
/**
 * GS Spectrum (01 01) and Enhancer (01 02) reproducers.
 *
 * Like the drive family, these types are absent from the JS engine's legacy
 * insertion list, so the SNR gate cannot speak for them: the JS side renders
 * every file here as thru.  Engagement is proven on the C side alone — render
 * each file with build/ss_render_c and check that the md5s group exactly
 * where the mechanisms predict (a rejected Q value bit-identical to the base,
 * a swept band audibly different, a control-source pair separating only when
 * the source is assigned).
 *
 *   node make_efx_spec_repro.mjs [outdir]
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

/** Saw-rich sustained chord: covers all eight spectrum bands and gives the
 * enhancer's 6.5 kHz highpass chain harmonics to catch. */
function phrase(startTick = TPQ) {
    const events = [];
    for (const [index, note] of [45, 52, 57, 64, 69, 76].entries()) {
        const at = startTick + index * (TPQ / 4);
        events.push(noteOn(at, CH, note, 104));
        events.push(noteOff(at + TPQ * 4, CH, note));
    }
    return events;
}

function ramp(controller, ticks, from, to, steps = 8) {
    const events = [];
    for (let i = 0; i <= steps; i++) {
        const at = ticks + (i * TPQ * 5) / steps;
        events.push(cc(at, CH, controller, Math.round(from + ((to - from) * i) / steps)));
    }
    return events;
}

const SPECTRUM = 0x0101;
const ENHANCER = 0x0102;
const THRU = 0x0000;

// EFX parameter numbers are DT1 a3 0x03..0x16 (parameter 1..20).
const P_BAND1 = 0x03; // Spectrum 1-8: band gains: index = value - 0x34 (0 = -12 dB, 12 = 0 dB at 0x40, 24 = +12 dB at 0x4c)
const P_BAND8 = 0x0a;
const P_Q = 0x0b; // Spectrum 9: Q index, limit 4
const P_SENS = 0x03; // Enhancer 1: sensitivity (0x40 = 4x, linear /16)
const P_MIX = 0x04; // Enhancer 2: wet mix level
const P_LOW_GAIN = 0x13; // Enhancer 17: low shelf gain (0x40 = 0 dB)
const P_HIGH_GAIN = 0x14; // Enhancer 18: high shelf gain
const P_PAN = 0x15; // Spectrum 19: pan
const P_LEVEL = 0x16; // both 20: output level

function file(events) {
    return buildFile([tempo(120), gsModeOn(0), program(TPQ / 4, CH, 25), ...events]);
}

/** Assign, select the type, then the parameter traffic and the phrase. */
function efxCase(type, setup) {
    return [efxAssign(TPQ / 2), efxType(TPQ / 2 + 1, type), ...setup, ...phrase()];
}

const at = TPQ / 2 + 2;

const flatBands = () => Array.from({ length: 8 }, (_, b) => efxParam(at + b, P_BAND1 + b, 0x40));

const files = {
    // Fallback reference: the JS engine renders every file below as this.
    "gs_efx_sp_thru.mid": file(efxCase(THRU, [])),

    // Spectrum defaults (non-flat band gains, Q 2, level 0x7f).
    "gs_efx_sp_base.mid": file(efxCase(SPECTRUM, [])),
    // All eight bands at 0 dB (parameter 0x40 = gain index 12): the cascade is
    // flat, so this sits close to the thru render through the mono mix.
    "gs_efx_sp_flat.mid": file(efxCase(SPECTRUM, flatBands())),
    // One band slammed: 0x4c = gain index 24 (+12 dB at center) on band 1
    // (250 Hz), and 127 clamping to the same index 24.
    "gs_efx_sp_band1_boost.mid": file(efxCase(SPECTRUM, [efxParam(at, P_BAND1, 0x4c)])),
    "gs_efx_sp_band1_clamp.mid": file(efxCase(SPECTRUM, [efxParam(at, P_BAND1, 127)])),
    // Band 8 (8 kHz) to gain index 0 (-12 dB): the top band cuts the treble note.
    "gs_efx_sp_band8_cut.mid": file(efxCase(SPECTRUM, [efxParam(at, P_BAND8, 0)])),

    // Q index at both ends of its range.
    "gs_efx_sp_q0.mid": file(efxCase(SPECTRUM, [efxParam(at, P_Q, 0)])),
    "gs_efx_sp_q4.mid": file(efxCase(SPECTRUM, [efxParam(at, P_Q, 4)])),
    // Negative controls: Q 5 and 127 exceed the limit and are ignored, so
    // both renders must be bit-identical to sp_base.
    "gs_efx_sp_q_reject5.mid": file(efxCase(SPECTRUM, [efxParam(at, P_Q, 5)])),
    "gs_efx_sp_q_reject127.mid": file(efxCase(SPECTRUM, [efxParam(at, P_Q, 127)])),

    // Pan hard left, output level 0.
    "gs_efx_sp_pan_left.mid": file(efxCase(SPECTRUM, [efxParam(at, P_PAN, 0)])),
    "gs_efx_sp_mute.mid": file(efxCase(SPECTRUM, [efxParam(at, P_LEVEL, 0)])),

    // EFX control source 1 -> pan (param 19): a CC 10 ramp steers the chord.
    "gs_efx_sp_cc_pan_on.mid": file(
        efxCase(SPECTRUM, [
            efxControlSource(at, 1, 10),
            efxControlDepth(at + 1, 1, 127),
            ...ramp(10, TPQ, 64, 127)
        ])
    ),
    "gs_efx_sp_cc_pan_off.mid": file(efxCase(SPECTRUM, [...ramp(10, TPQ, 64, 127)])),
    // EFX control source 2 -> level (param 20).  A depth of 127 only ever adds
    // (offsets 0..127), so the level parameter is pulled down to 0x20 in both
    // files: without the source it stays fixed, with it the CC 7 ramp climbs.
    "gs_efx_sp_cc_level_on.mid": file(
        efxCase(SPECTRUM, [
            efxParam(at, P_LEVEL, 0x20),
            efxControlSource(at + 2, 2, 7),
            efxControlDepth(at + 3, 2, 127),
            ...ramp(7, TPQ, 0, 127)
        ])
    ),
    "gs_efx_sp_cc_level_off.mid": file(
        efxCase(SPECTRUM, [efxParam(at, P_LEVEL, 0x20), ...ramp(7, TPQ, 0, 127)])
    ),

    // Enhancer defaults (sensitivity 0x40 = 4x, mix 0x7f, shelves 0x43/0x40).
    "gs_efx_en_base.mid": file(efxCase(ENHANCER, [])),
    // Sensitivity floor: parameter 0 is clamped to 1 (1/16 x) inside update.
    "gs_efx_en_sens_min.mid": file(efxCase(ENHANCER, [efxParam(at, P_SENS, 0)])),
    // Sensitivity max: 127/16 ~ 8x HF emphasis.
    "gs_efx_en_sens_max.mid": file(efxCase(ENHANCER, [efxParam(at, P_SENS, 127)])),
    // Dry mix: the wet path contributes levelGain(0) only.
    "gs_efx_en_mix0.mid": file(efxCase(ENHANCER, [efxParam(at, P_MIX, 0)])),
    // The 200 Hz / 4 kHz shelves hard down (gain 0) and hard up (127).
    "gs_efx_en_lowdown.mid": file(efxCase(ENHANCER, [efxParam(at, P_LOW_GAIN, 0)])),
    "gs_efx_en_highup.mid": file(efxCase(ENHANCER, [efxParam(at, P_HIGH_GAIN, 127)])),
    // Output level 0.
    "gs_efx_en_mute.mid": file(efxCase(ENHANCER, [efxParam(at, P_LEVEL, 0)])),

    // EFX control source 1 -> sensitivity (param 1).
    "gs_efx_en_cc_sens_on.mid": file(
        efxCase(ENHANCER, [
            efxControlSource(at, 1, 1),
            efxControlDepth(at + 1, 1, 127),
            ...ramp(1, TPQ, 0, 127)
        ])
    ),
    "gs_efx_en_cc_sens_off.mid": file(efxCase(ENHANCER, [...ramp(1, TPQ, 0, 127)])),
    // EFX control source 2 -> mix (param 2), mix pulled down to 0x20 in both
    // files so the source-2 offset (never negative at depth 127) is visible.
    "gs_efx_en_cc_mix_on.mid": file(
        efxCase(ENHANCER, [
            efxParam(at, P_MIX, 0x20),
            efxControlSource(at + 2, 2, 2),
            efxControlDepth(at + 3, 2, 127),
            ...ramp(2, TPQ, 0, 127)
        ])
    ),
    "gs_efx_en_cc_mix_off.mid": file(
        efxCase(ENHANCER, [efxParam(at, P_MIX, 0x20), ...ramp(2, TPQ, 0, 127)])
    )
};

const outDir = path.resolve(
    process.argv[2] ?? path.join(path.dirname(fileURLToPath(import.meta.url)), "efx_spec")
);
await fs.mkdir(outDir, { recursive: true });
for (const [name, bytes] of Object.entries(files)) {
    await fs.writeFile(path.join(outDir, name), bytes);
    console.log(`${name} -> ${path.join(outDir, name)}`);
}
