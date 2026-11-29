#!/usr/bin/env node
/**
 * GS Stereo Delay (01 50) and Mod Delay (01 51) reproducers.
 *
 * Like the drive, spectrum, dynamics, stereo chorus and multi-tap chorus
 * batches, these types are absent from the JS engine's legacy insertion list,
 * so the SNR gate cannot speak for them: the JS side renders every file here
 * as thru.  Engagement is proven on the C side alone — render each file with
 * build/ss_render_c and check that the md5s group exactly where the mechanisms
 * predict (a parameter outside its limit bit-identical to the base, an HF damp
 * of 120 bypassing like the 0x7f default, a modulation phase of 127 clamped to
 * the same 180 degrees as the 0x5a default, a level of 0 all silence).
 *
 * The control sources use the unused CCs 21 and 22 rather than 7 or 10, so the
 * "off" member of a pair differs from the "on" member only through the EFX
 * control path.
 *
 *   node make_efx_delay_repro.mjs [outdir]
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

/** A sustained pad: 500 ms of delay with a damped loop needs a steady input
 *  and seconds for the echoes to build and settle. */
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

const STEREO = 0x0150;
const MOD = 0x0151;
const THRU = 0x0000;

// Stereo Delay: 1 delay left, 2 delay right (Dly3), 3 feedback, 4 feedback
// mode (normal, cross), 5 phase left, 6 phase right, 8 HF damp.
const S_DELAY_L = 0x03;
const S_DELAY_R = 0x04;
const S_FEEDBACK = 0x05;
const S_MODE = 0x06;
const S_PHASE_L = 0x07;
const S_PHASE_R = 0x08;
const S_HF = 0x0a;

// Mod Delay: 1 delay left, 2 delay right, 3 feedback, 4 feedback mode,
// 5 rate (Rate1), 6 depth, 7 phase, 8 HF damp.
const M_DELAY_L = 0x03;
const M_DELAY_R = 0x04;
const M_FEEDBACK = 0x05;
const M_MODE = 0x06;
const M_RATE = 0x07;
const M_DEPTH = 0x08;
const M_PHASE = 0x09;
const M_HF = 0x0a;

// Both end with 16 balance, 17 low gain, 18 high gain, 20 level.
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

/** Control source 1 modulates a parameter (pulled to 0x20 in both members so
 *  the ramp has somewhere to climb) and source 2 modulates the balance. */
function controlPair(type, param1, setup) {
    return file(efxCase(type, [
        efxParam(at, param1, 0x20),
        ...setup,
        ...ramp(CC_RATE, TPQ, 0, 127),
        ...ramp(CC_BAL, TPQ, 0, 127)
    ]));
}

const files = {
    // Fallback reference: the JS engine renders every file below as this.
    "gs_efx_dl_thru.mid": file(efxCase(THRU, [])),

    // ── Stereo Delay (01 50) ───────────────────────────────────────────────
    // Defaults: delay L 0x65, delay R 0x74, feedback 0x58, mode 1 (cross),
    // both phases 0, HF damp 0x7f (Bypass), balance 0x30, EQ 0x40/0x40,
    // level 0x7f.
    "gs_efx_sy_base.mid": file(efxCase(STEREO, [])),
    // Feedback mode: the default is cross; 0 is the self-feedback loop, where
    // each line hears only its own echo.
    "gs_efx_sy_normal.mid": file(efxCase(STEREO, [efxParam(at, S_MODE, 0)])),
    // Limit 1 on the mode: 127 is ignored, so this is bit-identical to the
    // cross default.
    "gs_efx_sy_mode127.mid": file(efxCase(STEREO, [efxParam(at, S_MODE, 127)])),
    // The inverted phase is also 6 dB quieter on the hardware, so both
    // one-sided cases move only their own side.
    "gs_efx_sy_phase_l.mid": file(efxCase(STEREO, [efxParam(at, S_PHASE_L, 1)])),
    "gs_efx_sy_phase_r.mid": file(efxCase(STEREO, [efxParam(at, S_PHASE_R, 1)])),
    // Limit 1 on the phases as well: 127 is ignored, bit-identical to base.
    "gs_efx_sy_phase_l127.mid": file(efxCase(STEREO, [efxParam(at, S_PHASE_L, 127)])),
    // Feedback: 64 is no feedback at all (one echo per line), 0 is the same
    // magnitude inverted, 127 the +98 % regenerative loop.
    "gs_efx_sy_fb64.mid": file(efxCase(STEREO, [efxParam(at, S_FEEDBACK, 64)])),
    "gs_efx_sy_fb0.mid": file(efxCase(STEREO, [efxParam(at, S_FEEDBACK, 0)])),
    "gs_efx_sy_fb127.mid": file(efxCase(STEREO, [efxParam(at, S_FEEDBACK, 127)])),
    // The HF damp is Bypass from 120 on, so 120 reads the same Infinity as the
    // 0x7f default (bit-identical to base); 0 is its 315 Hz corner.
    "gs_efx_sy_hf120.mid": file(efxCase(STEREO, [efxParam(at, S_HF, 120)])),
    "gs_efx_sy_hf0.mid": file(efxCase(STEREO, [efxParam(at, S_HF, 0)])),
    // The Dly3 column: 0 clamps to one 32 kHz sample, 127 is its 500 ms top.
    "gs_efx_sy_delay_l0.mid": file(efxCase(STEREO, [efxParam(at, S_DELAY_L, 0)])),
    "gs_efx_sy_delay_l127.mid": file(efxCase(STEREO, [efxParam(at, S_DELAY_L, 127)])),
    // Balance 0: dry + EQ only; 127: the echoes alone.
    "gs_efx_sy_dry.mid": file(efxCase(STEREO, [efxParam(at, C_BAL, 0)])),
    "gs_efx_sy_wet.mid": file(efxCase(STEREO, [efxParam(at, C_BAL, 127)])),
    // Level 0: the whole effect, dry included, is silent.
    "gs_efx_sy_mute.mid": file(efxCase(STEREO, [efxParam(at, C_LEVEL, 0)])),
    // EFX control source 1 -> feedback (param 3), source 2 -> balance.
    "gs_efx_sy_cc_on.mid": controlPair(STEREO, S_FEEDBACK, [
        efxControlSource(at + 1, 1, CC_RATE),
        efxControlDepth(at + 2, 1, 127),
        efxControlSource(at + 3, 2, CC_BAL),
        efxControlDepth(at + 4, 2, 127)
    ]),
    "gs_efx_sy_cc_off.mid": controlPair(STEREO, S_FEEDBACK, []),

    // ── Mod Delay (01 51) ──────────────────────────────────────────────────
    // Defaults: delay L 0x5a, delay R 0x6c, feedback 0x58, mode 1 (cross),
    // rate 0x0c, depth 0x15, phase 0x5a, HF damp 0x7f (Bypass), balance 0x28,
    // EQ 0x40/0x40, level 0x7f.
    "gs_efx_md_base.mid": file(efxCase(MOD, [])),
    // Feedback mode again: normal vs the cross default; 127 ignored.
    "gs_efx_md_normal.mid": file(efxCase(MOD, [efxParam(at, M_MODE, 0)])),
    "gs_efx_md_mode127.mid": file(efxCase(MOD, [efxParam(at, M_MODE, 127)])),
    // Depth 0 leaves the modulation lines reading straight through, so the
    // phase has nothing to offset: at depth 0, phase 0 and phase 127 are
    // bit-identical.  At the default depth they separate.
    "gs_efx_md_depth0.mid": file(efxCase(MOD, [efxParam(at, M_DEPTH, 0)])),
    "gs_efx_md_depth0_phase0.mid": file(efxCase(MOD, [
        efxParam(at, M_DEPTH, 0), efxParam(at, M_PHASE, 0)
    ])),
    "gs_efx_md_depth127.mid": file(efxCase(MOD, [efxParam(at, M_DEPTH, 127)])),
    // The chorus phase clamps at 180 degrees, so 127 is the same read offset as
    // the 0x5a default (bit-identical to base); 0 puts both modulation lines in
    // phase.
    "gs_efx_md_phase127.mid": file(efxCase(MOD, [efxParam(at, M_PHASE, 127)])),
    "gs_efx_md_phase0.mid": file(efxCase(MOD, [efxParam(at, M_PHASE, 0)])),
    // Rate 0.05 Hz (a nearly still swing) against its top rate.
    "gs_efx_md_rate0.mid": file(efxCase(MOD, [efxParam(at, M_RATE, 0)])),
    "gs_efx_md_rate127.mid": file(efxCase(MOD, [efxParam(at, M_RATE, 127)])),
    // No feedback here: the modulation runs on the raw damped echoes.
    "gs_efx_md_fb64.mid": file(efxCase(MOD, [efxParam(at, M_FEEDBACK, 64)])),
    // HF damp 120 bypasses like the default; 0 damps the echo loop to 315 Hz.
    "gs_efx_md_hf120.mid": file(efxCase(MOD, [efxParam(at, M_HF, 120)])),
    "gs_efx_md_hf0.mid": file(efxCase(MOD, [efxParam(at, M_HF, 0)])),
    // Balance 0: dry + EQ only; 127: the modulated echoes alone.
    "gs_efx_md_dry.mid": file(efxCase(MOD, [efxParam(at, C_BAL, 0)])),
    "gs_efx_md_wet.mid": file(efxCase(MOD, [efxParam(at, C_BAL, 127)])),
    // Level 0: the whole effect is silent.
    "gs_efx_md_mute.mid": file(efxCase(MOD, [efxParam(at, C_LEVEL, 0)])),
    // EFX control source 1 -> rate (param 5), source 2 -> balance.  (This
    // type's feedback is not control-scaled, so no case here claims to move
    // it: md_cc_on/md_cc_off separate only through the rate and balance.)
    "gs_efx_md_cc_on.mid": controlPair(MOD, M_RATE, [
        efxControlSource(at + 1, 1, CC_RATE),
        efxControlDepth(at + 2, 1, 127),
        efxControlSource(at + 3, 2, CC_BAL),
        efxControlDepth(at + 4, 2, 127)
    ]),
    "gs_efx_md_cc_off.mid": controlPair(MOD, M_RATE, [])
};

const outDir = path.resolve(
    process.argv[2] ?? path.join(path.dirname(fileURLToPath(import.meta.url)), "efx_delay")
);
await fs.mkdir(outDir, { recursive: true });
for (const [name, bytes] of Object.entries(files)) {
    await fs.writeFile(path.join(outDir, name), bytes);
    console.log(`${name} -> ${path.join(outDir, name)}`);
}
