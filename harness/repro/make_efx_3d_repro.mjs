#!/usr/bin/env node
/**
 * GS 3D Chorus (01 44), 3D Delay (01 57), 3D Auto (01 70) and 3D Manual
 * (01 71) reproducers.
 *
 * As with the earlier GS EFX batches, these types are absent from the JS
 * engine's legacy insertion list, so the SNR gate cannot speak for them: the
 * JS side renders every file here as thru.  Engagement is proven on the C
 * side alone — render each file with build/ss_render_c and check that the md5s
 * group exactly where the mechanisms predict:
 *
 *   - the output switch (param 15) is a two-way switch on all four types, so
 *     writing 2 or 127 is refused and reads as the speaker default;
 *   - 3D Manual's azimuth comes from a column that steps by 12 degrees, the
 *     same spacing as the HRTF set table, so 0 and 5 (-180) and 32 and 33
 *     (-96) are bit-identical while 5 and 6 (a whole set apart) are not;
 *   - 3D Auto stops at its azimuth when the turn is off, so with the azimuth
 *     already at the start position (the front, where a reset puts it) the
 *     direction switch makes no difference and the render joins 3D Manual at
 *     that azimuth; a stop half a turn away runs there through its own side's
 *     sets, so the two directions differ until they meet at the stop;
 *   - 3D Chorus's pre delay floor and 3D Delay's Dly3 floor mean a 0 and the
 *     column's own minimum agree;
 *   - a balance of 0 leaves only the shared dry stage, so 3D Chorus and 3D
 *     Delay agree bit for bit once their levels match, and a level of 0 is
 *     silence for all four.
 *
 * The control sources use the unused CCs 21 and 22 rather than 7 or 10, so the
 * "off" member of a pair differs from the "on" member only through the EFX
 * control path.
 *
 *   node make_efx_3d_repro.mjs [outdir]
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

/** A sustained pad: the 3D stages need a steady input, and 3D Auto needs
 *  seconds enough to turn through the HRTF sets. */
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

const CHORUS = 0x0144;
const DELAY = 0x0157;
const AUTO = 0x0170;
const MANUAL = 0x0171;
const THRU = 0x0000;

// 3D Chorus: 1 pre delay, 2 rate, 3 depth.
const C_PRE = 0x03;
const C_RATE = 0x04;
const C_DEPTH = 0x05;

// 3D Delay: 1-3 center, left, right delay, 4 feedback, 5-7 level center, left,
// right, 8 HF damp.
const D_CENTER = 0x03;
const D_LEFT = 0x04;
const D_RIGHT = 0x05;
const D_FEEDBACK = 0x06;
const D_LEVEL_C = 0x07;
const D_LEVEL_L = 0x08;
const D_LEVEL_R = 0x09;
const D_HF = 0x0a;

// 3D Auto: 1 azimuth, 2 speed, 3 clockwise, 4 turn.  3D Manual: 1 azimuth.
const A_SPEED = 0x04;
const A_CLOCKWISE = 0x05;
const A_TURN = 0x06;
const AZIMUTH = 0x03;

// The shared tail: 15 output, 16 balance, 17 low gain, 18 high gain, 20 level.
// (Auto and Manual take no balance or EQ: their level is param 20.)
const C_OUTPUT = 0x11;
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

const files = {
    // Fallback reference: the JS engine renders every file below as this.
    "gs_efx_3d_thru.mid": file(efxCase(THRU, [])),

    // ── 3D Chorus (01 44) ──────────────────────────────────────────────────
    // Defaults: pre delay 0x0a (10 ms), rate 0x08, depth 0x48, output speaker,
    // balance 0x40, EQ 0x40/0x40, level 0x50.
    "gs_efx_3c_base.mid": file(efxCase(CHORUS, [])),
    // The pre delay is floored at one 32 kHz sample, and the early voice pair
    // reads one sample before the late pair, so a 0 pre delay still separates
    // the two sides by that sample.
    "gs_efx_3c_pre0.mid": file(efxCase(CHORUS, [efxParam(at, C_PRE, 0)])),
    "gs_efx_3c_pre1.mid": file(efxCase(CHORUS, [efxParam(at, C_PRE, 1)])),
    // The depth column is exponential: 0 is no swing at all, which is the one
    // case where the four reads collapse onto each other.
    "gs_efx_3c_depth0.mid": file(efxCase(CHORUS, [efxParam(at, C_DEPTH, 0)])),
    "gs_efx_3c_depth127.mid": file(efxCase(CHORUS, [efxParam(at, C_DEPTH, 127)])),
    // The rate is Rate1 (turns per second, quantized to the hardware's phase
    // step); 0 is the column's 0.05 Hz floor.
    "gs_efx_3c_rate0.mid": file(efxCase(CHORUS, [efxParam(at, C_RATE, 0)])),
    "gs_efx_3c_rate127.mid": file(efxCase(CHORUS, [efxParam(at, C_RATE, 127)])),
    // The output switch: phones, and two refusals that must read as the
    // speaker default (bit-identical to base).
    "gs_efx_3c_phones.mid": file(efxCase(CHORUS, [efxParam(at, C_OUTPUT, 1)])),
    "gs_efx_3c_out2.mid": file(efxCase(CHORUS, [efxParam(at, C_OUTPUT, 2)])),
    "gs_efx_3c_out127.mid": file(efxCase(CHORUS, [efxParam(at, C_OUTPUT, 127)])),
    // Balance 0: the dry stage alone, which 3D Delay shares at the same level;
    // 127: the chorus alone.
    "gs_efx_3c_dry.mid": file(efxCase(CHORUS, [efxParam(at, C_BAL, 0), efxParam(at, C_LEVEL, 0x7f)])),
    "gs_efx_3c_wet.mid": file(efxCase(CHORUS, [efxParam(at, C_BAL, 127)])),
    // Level 0: the whole effect, dry included, is silent.
    "gs_efx_3c_mute.mid": file(efxCase(CHORUS, [efxParam(at, C_LEVEL, 0)])),
    // EFX control source 1 -> rate (param 2), source 2 -> balance.
    "gs_efx_3c_cc_on.mid": file(efxCase(CHORUS, [
        efxParam(at, C_RATE, 0x20),
        efxControlSource(at + 1, 1, CC_A), efxControlDepth(at + 2, 1, 127),
        efxControlSource(at + 3, 2, CC_B), efxControlDepth(at + 4, 2, 127),
        ...ramp(CC_A, TPQ, 0, 127), ...ramp(CC_B, TPQ, 0, 127)
    ])),
    "gs_efx_3c_cc_off.mid": file(efxCase(CHORUS, [
        efxParam(at, C_RATE, 0x20),
        ...ramp(CC_A, TPQ, 0, 127), ...ramp(CC_B, TPQ, 0, 127)
    ])),

    // ── 3D Delay (01 57) ───────────────────────────────────────────────────
    // Defaults: center 0x74, left 0x6a, right 0x6e delay, feedback 0x50,
    // levels 0x28 / 0x40 / 0x40, HF damp 0x7f (Bypass), output speaker,
    // balance 0x30, EQ 0x40/0x40, level 0x7f.
    "gs_efx_3d_base.mid": file(efxCase(DELAY, [])),
    // The Dly3 column floors at 200 ms; a feedback of 64 is the empty loop,
    // 0 the same magnitude inverted, 127 the +98 % regenerative one.
    "gs_efx_3d_fb64.mid": file(efxCase(DELAY, [efxParam(at, D_FEEDBACK, 64)])),
    "gs_efx_3d_fb0.mid": file(efxCase(DELAY, [efxParam(at, D_FEEDBACK, 0)])),
    "gs_efx_3d_fb127.mid": file(efxCase(DELAY, [efxParam(at, D_FEEDBACK, 127)])),
    // The HF damp is Bypass from 120 on, so 120 reads the same Infinity as the
    // 0x7f default (bit-identical to base); 0 is its 315 Hz corner.
    "gs_efx_3d_hf120.mid": file(efxCase(DELAY, [efxParam(at, D_HF, 120)])),
    "gs_efx_3d_hf0.mid": file(efxCase(DELAY, [efxParam(at, D_HF, 0)])),
    // The three taps: the center goes to both sides, the left and right taps
    // through the two 3D stages, so silencing one moves only that path.
    "gs_efx_3d_center.mid": file(efxCase(DELAY, [
        efxParam(at, D_LEVEL_L, 0), efxParam(at, D_LEVEL_R, 0), efxParam(at, C_BAL, 127)
    ])),
    "gs_efx_3d_sides.mid": file(efxCase(DELAY, [efxParam(at, D_LEVEL_C, 0), efxParam(at, C_BAL, 127)])),
    // The tap times: the Dly3 column runs 200 to 500 ms, and every stage tap
    // reads one 32 kHz sample before its stereo partner.
    "gs_efx_3d_time0.mid": file(efxCase(DELAY, [
        efxParam(at, D_CENTER, 0), efxParam(at, D_LEFT, 0), efxParam(at, D_RIGHT, 0)
    ])),
    "gs_efx_3d_time127.mid": file(efxCase(DELAY, [
        efxParam(at, D_CENTER, 127), efxParam(at, D_LEFT, 127), efxParam(at, D_RIGHT, 127)
    ])),
    // The output switch again: phones, and refusals that read as speaker.
    "gs_efx_3d_phones.mid": file(efxCase(DELAY, [efxParam(at, C_OUTPUT, 1)])),
    "gs_efx_3d_out127.mid": file(efxCase(DELAY, [efxParam(at, C_OUTPUT, 127)])),
    // Balance 0 at the level 3D Chorus uses above: the dry stage alone, so the
    // two types must agree bit for bit; 127: the taps alone.
    "gs_efx_3d_dry.mid": file(efxCase(DELAY, [efxParam(at, C_BAL, 0), efxParam(at, C_LEVEL, 0x7f)])),
    "gs_efx_3d_wet.mid": file(efxCase(DELAY, [efxParam(at, C_BAL, 127)])),
    // Level 0: silence.
    "gs_efx_3d_mute.mid": file(efxCase(DELAY, [efxParam(at, C_LEVEL, 0)])),
    // EFX control source 1 -> feedback (param 4), source 2 -> balance.
    "gs_efx_3d_cc_on.mid": file(efxCase(DELAY, [
        efxParam(at, D_FEEDBACK, 0x20),
        efxControlSource(at + 1, 1, CC_A), efxControlDepth(at + 2, 1, 127),
        efxControlSource(at + 3, 2, CC_B), efxControlDepth(at + 4, 2, 127),
        ...ramp(CC_A, TPQ, 0, 127), ...ramp(CC_B, TPQ, 0, 127)
    ])),
    "gs_efx_3d_cc_off.mid": file(efxCase(DELAY, [
        efxParam(at, D_FEEDBACK, 0x20),
        ...ramp(CC_A, TPQ, 0, 127), ...ramp(CC_B, TPQ, 0, 127)
    ])),

    // ── 3D Auto (01 70) ────────────────────────────────────────────────────
    // Defaults: azimuth 0x40 (0 degrees, straight ahead), speed 0x19,
    // clockwise, turning, output speaker, level 0x7f.
    "gs_efx_3a_base.mid": file(efxCase(AUTO, [])),
    // Turned off it runs on until it reaches the azimuth and stops there, so
    // it lands somewhere fixed instead of circling.  At the default azimuth
    // that stop is where the reset put it (the front), so it stops on the very
    // first sample from either side and lands on the same still set as 3D
    // Manual at that azimuth.
    "gs_efx_3a_turn0.mid": file(efxCase(AUTO, [efxParam(at, A_TURN, 0)])),
    "gs_efx_3a_turn0_ccw.mid": file(efxCase(AUTO, [
        efxParam(at, A_TURN, 0), efxParam(at, A_CLOCKWISE, 0)
    ])),
    // A stop half a turn away is a different story: behind (0) is as far in one
    // direction as the other, so both run the whole way round, through the
    // sets of their own side, and only meet once they are both stopped.
    "gs_efx_3a_az0_turn0.mid": file(efxCase(AUTO, [
        efxParam(at, AZIMUTH, 0), efxParam(at, A_TURN, 0)
    ])),
    "gs_efx_3a_az0_turn0_ccw.mid": file(efxCase(AUTO, [
        efxParam(at, AZIMUTH, 0), efxParam(at, A_TURN, 0), efxParam(at, A_CLOCKWISE, 0)
    ])),
    // The direction does matter while it is turning, and the speed column runs
    // 0.05 to 10 turns per second.
    "gs_efx_3a_ccw.mid": file(efxCase(AUTO, [efxParam(at, A_CLOCKWISE, 0)])),
    "gs_efx_3a_speed0.mid": file(efxCase(AUTO, [efxParam(at, A_SPEED, 0)])),
    "gs_efx_3a_speed127.mid": file(efxCase(AUTO, [efxParam(at, A_SPEED, 127)])),
    // The azimuth where it stops: the column steps by 12 degrees, so 64 and 65
    // are both 0 degrees (bit-identical) while 32 (-96) is a whole set away.
    "gs_efx_3a_az65.mid": file(efxCase(AUTO, [efxParam(at, AZIMUTH, 65)])),
    "gs_efx_3a_az32.mid": file(efxCase(AUTO, [efxParam(at, AZIMUTH, 32)])),
    // The two switch refusals: 127 is out of range for both, so they read as
    // the defaults (bit-identical to base).
    "gs_efx_3a_cw127.mid": file(efxCase(AUTO, [efxParam(at, A_CLOCKWISE, 127)])),
    "gs_efx_3a_turn127.mid": file(efxCase(AUTO, [efxParam(at, A_TURN, 127)])),
    // The output switch: phones pass the pair through uncancelled.
    "gs_efx_3a_phones.mid": file(efxCase(AUTO, [efxParam(at, C_OUTPUT, 1)])),
    "gs_efx_3a_out2.mid": file(efxCase(AUTO, [efxParam(at, C_OUTPUT, 2)])),
    // Level 0: silence.
    "gs_efx_3a_mute.mid": file(efxCase(AUTO, [efxParam(at, C_LEVEL, 0)])),
    // EFX control source 1 -> speed (param 2), source 2 -> the turn switch,
    // which the offset moves in steps of 64.
    "gs_efx_3a_cc_on.mid": file(efxCase(AUTO, [
        efxParam(at, A_SPEED, 0x20),
        efxControlSource(at + 1, 1, CC_A), efxControlDepth(at + 2, 1, 127),
        efxControlSource(at + 3, 2, CC_B), efxControlDepth(at + 4, 2, 127),
        ...ramp(CC_A, TPQ, 0, 127), ...ramp(CC_B, TPQ, 0, 127)
    ])),
    "gs_efx_3a_cc_off.mid": file(efxCase(AUTO, [
        efxParam(at, A_SPEED, 0x20),
        ...ramp(CC_A, TPQ, 0, 127), ...ramp(CC_B, TPQ, 0, 127)
    ])),

    // ── 3D Manual (01 71) ──────────────────────────────────────────────────
    // Defaults: azimuth 0x40 (0 degrees, straight ahead), output speaker,
    // level 0x7f.
    "gs_efx_3m_base.mid": file(efxCase(MANUAL, [])),
    // The azimuth column steps by 12 degrees, the same spacing as the HRTF set
    // table, so each pair below is one and the same position.
    "gs_efx_3m_az5.mid": file(efxCase(MANUAL, [efxParam(at, AZIMUTH, 5)])),
    "gs_efx_3m_az6.mid": file(efxCase(MANUAL, [efxParam(at, AZIMUTH, 6)])),
    "gs_efx_3m_az32.mid": file(efxCase(MANUAL, [efxParam(at, AZIMUTH, 32)])),
    "gs_efx_3m_az33.mid": file(efxCase(MANUAL, [efxParam(at, AZIMUTH, 33)])),
    "gs_efx_3m_az65.mid": file(efxCase(MANUAL, [efxParam(at, AZIMUTH, 65)])),
    // The column wraps: 126 is back at -180 degrees, the same position as 0.
    "gs_efx_3m_az126.mid": file(efxCase(MANUAL, [efxParam(at, AZIMUTH, 126)])),
    // The side of the head: 96 is +96 degrees (the right ear is the near one),
    // 16 the mirror image on the left.
    "gs_efx_3m_az96.mid": file(efxCase(MANUAL, [efxParam(at, AZIMUTH, 96)])),
    "gs_efx_3m_az16.mid": file(efxCase(MANUAL, [efxParam(at, AZIMUTH, 16)])),
    // The output switch and its refusals.
    "gs_efx_3m_phones.mid": file(efxCase(MANUAL, [efxParam(at, C_OUTPUT, 1)])),
    "gs_efx_3m_out127.mid": file(efxCase(MANUAL, [efxParam(at, C_OUTPUT, 127)])),
    // Level 0: silence.
    "gs_efx_3m_mute.mid": file(efxCase(MANUAL, [efxParam(at, C_LEVEL, 0)])),
    // EFX control source 1 -> azimuth (param 1), source 2 -> level.
    "gs_efx_3m_cc_on.mid": file(efxCase(MANUAL, [
        efxParam(at, AZIMUTH, 0x20),
        efxControlSource(at + 1, 1, CC_A), efxControlDepth(at + 2, 1, 127),
        efxControlSource(at + 3, 2, CC_B), efxControlDepth(at + 4, 2, 127),
        ...ramp(CC_A, TPQ, 0, 127), ...ramp(CC_B, TPQ, 0, 127)
    ])),
    "gs_efx_3m_cc_off.mid": file(efxCase(MANUAL, [
        efxParam(at, AZIMUTH, 0x20),
        ...ramp(CC_A, TPQ, 0, 127), ...ramp(CC_B, TPQ, 0, 127)
    ])),
    // The control offset's sign: a depth of 1 makes the offset negative, so
    // the azimuth winds the other way down the column.
    "gs_efx_3m_az_neg.mid": file(efxCase(MANUAL, [
        efxParam(at, AZIMUTH, 0x60),
        efxControlSource(at + 1, 1, CC_A), efxControlDepth(at + 2, 1, 1),
        ...ramp(CC_A, TPQ, 0, 127)
    ])),
    "gs_efx_3m_az_off.mid": file(efxCase(MANUAL, [
        efxParam(at, AZIMUTH, 0x60),
        efxControlSource(at + 1, 1, CC_A), efxControlDepth(at + 2, 1, 64),
        ...ramp(CC_A, TPQ, 0, 127)
    ]))
};

const outDir = path.resolve(
    process.argv[2] ?? path.join(path.dirname(fileURLToPath(import.meta.url)), "efx_3d")
);
await fs.mkdir(outDir, { recursive: true });
for (const [name, bytes] of Object.entries(files)) {
    await fs.writeFile(path.join(outDir, name), bytes);
    console.log(`${name} -> ${path.join(outDir, name)}`);
}
