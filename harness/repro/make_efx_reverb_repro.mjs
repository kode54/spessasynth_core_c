#!/usr/bin/env node
/**
 * GS reverb reproducers: Reverb (01 55) and Gate Reverb (01 56).
 *
 * Each file moves one parameter of one type, or removes one of the gains
 * around one block, so a difference between two renders — or between the two
 * engines — points at one mechanism.  The predictions below are what the md5
 * groups must show; they hold on the C side alone, and the same files run
 * through both engines measure the same mechanisms against upstream.
 *
 *   - the parameter limits reject a write instead of clamping it, so a 127
 *     leaves the previous value standing: the Reverb refuses 127 on its type
 *     (limit 5) and renders a type of 5 then a 127 as 5; the Gate Reverb
 *     refuses 127 on its type (limit 3) and renders a type of 3 then a 127
 *     as 3;
 *   - what the program already has is the bare render: the Reverb's defaults
 *     are type 3 (Stage 1), pre delay 0x70 (74 ms), time 0x78, HF 0x68,
 *     balance 0x40, EQ 0x40 / 0x40 and level 0x7f, and each written back
 *     keeps the bare render (t3, p112, time120, hf104, b64); the Gate
 *     Reverb's are type 0 (Normal), pre delay 0x05 (0.5 ms), gate 0x0c
 *     (65 ms), balance 0x2a, EQ 0x40 / 0x3d and level 0x70 (t0, p5, g12,
 *     b42);
 *   - the gate time clamps at parameter 99 inside the type, so gate 99, 100
 *     and 127 are one render (500 ms);
 *   - the balance is glue's wet/dry ramps: wet is exactly nothing up to 14,
 *     so the Reverb's b0 and b14 are one render and inside it its type, time,
 *     HF and pre delay cannot be heard (b0_t0, b0_time0, b0_hf127, b0_p0 all
 *     join them); the same for the Gate Reverb's type and gate time
 *     (b0_t3, b0_g0);
 *   - dry is exactly nothing from 114, so b114 and b127 of either type are
 *     one render each, and at 64 both gains sit at 127/128 (the Reverb's
 *     default);
 *   - the HF column bypasses the damp from 120 (infinite corner, filter
 *     off): hf120 and hf127 are one render, and hf119 is not;
 *   - the shelf gains clamp at plus and minus 12 dB: low gain 0 and 1 of
 *     either type are one render, high gain 0x70 and 0x7f are one;
 *   - the output level gates everything after it: level 0 on either type
 *     renders the same digital silence as each other (rv_mute, rv_mute_t0,
 *     rv_mute_b127, gr_mute, gr_mute_t3), and no other parameter of either
 *     can move that;
 *   - the EFX control sources, on the otherwise unused CCs 21 and 22: source
 *     1 moves the Reverb's time and the Gate Reverb's balance, source 2 the
 *     Reverb's balance and the Gate Reverb's level; each on / off pair with
 *     room to move renders differently;
 *   - the control offset is added and clamped, not wrapped, so a source at
 *     the top of a parameter's range cannot move it up: a time of 0x7f, a
 *     balance of 0x7f and a level of 0x7f each hold under a full-depth
 *     source (and the balance ones render as the bare b127 files); and a
 *     depth of 1 makes the offset minus the controller value, which from a
 *     time of 0 can never move (rv_neg_on, rv_neg_off and rv_time0 are one
 *     render).
 *
 *   node make_efx_reverb_repro.mjs [outdir]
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

/** A sustained chord with harmonics enough for a reverb tail to settle on,
 *  long enough for a 500 ms gate and a long time to finish. */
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

const RV = 0x0155;
const GR = 0x0156;
const THRU = 0x0000;

// Reverb (DT1 a3 = index + 3): 1 type, 2 pre delay, 3 time, 4 HF damp,
// 16 balance, 17 low gain, 18 high gain, 20 level.
const R_TYPE = 0;
const R_PRE = 1;
const R_TIME = 2;
const R_HF = 3;
const R_BAL = 15;
const R_LOW = 16;
const R_HIGH = 17;
const R_LEVEL = 19;

// Gate Reverb: 1 type, 2 pre delay, 3 gate time, 16 balance, 17 low gain,
// 18 high gain, 20 level.
const G_TYPE = 0;
const G_PRE = 1;
const G_GATE = 2;
const G_BAL = 15;
const G_LOW = 16;
const G_HIGH = 17;
const G_LEVEL = 19;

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
    "gs_efx_rv_thru.mid": file(THRU, []),

    // ── Reverb (01 55) ─────────────────────────────────────────────────────
    // Defaults: type 3 (Stage 1), pre delay 0x70 (74 ms), time 0x78 (0.701
    // per tank pass), HF 0x68 (a damped corner), balance 0x40 (both gains
    // 127/128), EQ 0x40 / 0x40 (flat), level 0x7f.
    "gs_efx_rv_base.mid": file(RV, []),
    // The type: 0-1 Room, 2-3 Stage, 4-5 Hall; the odd one drops the input
    // low pass.  t3 writes the default back: same render.
    "gs_efx_rv_t0.mid": file(RV, [efxParam(at, R_TYPE, 0)]),
    "gs_efx_rv_t1.mid": file(RV, [efxParam(at, R_TYPE, 1)]),
    "gs_efx_rv_t2.mid": file(RV, [efxParam(at, R_TYPE, 2)]),
    "gs_efx_rv_t3.mid": file(RV, [efxParam(at, R_TYPE, 3)]),
    "gs_efx_rv_t4.mid": file(RV, [efxParam(at, R_TYPE, 4)]),
    "gs_efx_rv_t5.mid": file(RV, [efxParam(at, R_TYPE, 5)]),
    "gs_efx_rv_t_rej.mid": file(RV, [efxParam(at, R_TYPE, 127)]),
    "gs_efx_rv_t5_rej.mid": thenReject(RV, R_TYPE, 5),
    // The pre delay (PreDly column): 0 is one 32 kHz sample, 0x70 the
    // default 74 ms, 127 the column's 100 ms.  p112 is the default.
    "gs_efx_rv_p0.mid": file(RV, [efxParam(at, R_PRE, 0)]),
    "gs_efx_rv_p15.mid": file(RV, [efxParam(at, R_PRE, 15)]),
    "gs_efx_rv_p112.mid": file(RV, [efxParam(at, R_PRE, 112)]),
    "gs_efx_rv_p127.mid": file(RV, [efxParam(at, R_PRE, 127)]),
    // The time: the gain per tank pass, 0 to 0.742.  time120 is the default.
    "gs_efx_rv_time0.mid": file(RV, [efxParam(at, R_TIME, 0)]),
    "gs_efx_rv_time120.mid": file(RV, [efxParam(at, R_TIME, 120)]),
    "gs_efx_rv_time127.mid": file(RV, [efxParam(at, R_TIME, 127)]),
    // The HF column: a damp corner up to 119, Bypass (filter off) from 120.
    // hf104 is the default.
    "gs_efx_rv_hf0.mid": file(RV, [efxParam(at, R_HF, 0)]),
    "gs_efx_rv_hf104.mid": file(RV, [efxParam(at, R_HF, 104)]),
    "gs_efx_rv_hf119.mid": file(RV, [efxParam(at, R_HF, 119)]),
    "gs_efx_rv_hf120.mid": file(RV, [efxParam(at, R_HF, 120)]),
    "gs_efx_rv_hf127.mid": file(RV, [efxParam(at, R_HF, 127)]),
    // The balance: wet is exactly nothing up to 14, dry exactly nothing from
    // 114, both 127/128 at 64 (the default).
    "gs_efx_rv_b0.mid": file(RV, [efxParam(at, R_BAL, 0)]),
    "gs_efx_rv_b14.mid": file(RV, [efxParam(at, R_BAL, 14)]),
    "gs_efx_rv_b64.mid": file(RV, [efxParam(at, R_BAL, 64)]),
    "gs_efx_rv_b114.mid": file(RV, [efxParam(at, R_BAL, 114)]),
    "gs_efx_rv_b127.mid": file(RV, [efxParam(at, R_BAL, 127)]),
    // Dry only: nothing inside the reverb can be heard.
    "gs_efx_rv_b0_t0.mid": file(RV, [efxParam(at, R_BAL, 0), efxParam(at + 1, R_TYPE, 0)]),
    "gs_efx_rv_b0_time0.mid": file(RV, [efxParam(at, R_BAL, 0), efxParam(at + 1, R_TIME, 0)]),
    "gs_efx_rv_b0_hf127.mid": file(RV, [efxParam(at, R_BAL, 0), efxParam(at + 1, R_HF, 127)]),
    "gs_efx_rv_b0_p0.mid": file(RV, [efxParam(at, R_BAL, 0), efxParam(at + 1, R_PRE, 0)]),
    // The shelf gains clamp at plus and minus 12 dB.
    "gs_efx_rv_low0.mid": file(RV, [efxParam(at, R_LOW, 0)]),
    "gs_efx_rv_low1.mid": file(RV, [efxParam(at, R_LOW, 1)]),
    "gs_efx_rv_high112.mid": file(RV, [efxParam(at, R_HIGH, 112)]),
    "gs_efx_rv_high127.mid": file(RV, [efxParam(at, R_HIGH, 127)]),
    // The output level gates the whole type.
    "gs_efx_rv_mute.mid": file(RV, [efxParam(at, R_LEVEL, 0)]),
    "gs_efx_rv_mute_t0.mid": file(RV, [efxParam(at, R_LEVEL, 0), efxParam(at + 1, R_TYPE, 0)]),
    "gs_efx_rv_mute_b127.mid": file(RV, [efxParam(at, R_LEVEL, 0), efxParam(at + 1, R_BAL, 127)]),
    // Control source 1 on the time (parameter 3): the default 0x78 has room
    // to move up, a 0x7f does not.
    "gs_efx_rv_time_on.mid": controlOn(RV, [], [[1, R_TIME, null]]),
    "gs_efx_rv_time_off.mid": controlOff(RV, []),
    "gs_efx_rv_time_top_on.mid": controlOn(RV, [efxParam(at, R_TIME, 127)], [[1, R_TIME, null]]),
    "gs_efx_rv_time_top_off.mid": controlOff(RV, [efxParam(at, R_TIME, 127)]),
    // Control source 2 on the balance (parameter 16): at 64 it moves, at 0x7f
    // it cannot move up (so the pair renders as b127).
    "gs_efx_rv_bal64_on.mid": controlOn(RV, [], [[2, R_BAL, null]]),
    "gs_efx_rv_bal64_off.mid": controlOff(RV, []),
    "gs_efx_rv_bal_top_on.mid": controlOn(RV, [efxParam(at, R_BAL, 127)], [[2, R_BAL, null]]),
    "gs_efx_rv_bal_top_off.mid": controlOff(RV, [efxParam(at, R_BAL, 127)]),
    // At depth 1 the offset is minus the controller value, so from a time of
    // 0 it can never move.
    "gs_efx_rv_neg_on.mid": controlOn(RV, [efxParam(at, R_TIME, 0)], [[1, R_TIME, null]], 1),
    "gs_efx_rv_neg_off.mid": controlOff(RV, [efxParam(at, R_TIME, 0)]),

    // ── Gate Reverb (01 56) ────────────────────────────────────────────────
    // Defaults: type 0 (Normal), pre delay 0x05 (0.5 ms), gate 0x0c (12 ->
    // 65 ms), balance 0x2a (dry 127/128, wet 71/128), EQ 0x40 / 0x3d (-3 dB
    // high), level 0x70.
    "gs_efx_gr_base.mid": file(GR, []),
    // The type: Normal, Reverse (rising), Sweep 1 (left rising, right
    // falling), Sweep 2 (the mirror).  t0 writes the default back.
    "gs_efx_gr_t0.mid": file(GR, [efxParam(at, G_TYPE, 0)]),
    "gs_efx_gr_t1.mid": file(GR, [efxParam(at, G_TYPE, 1)]),
    "gs_efx_gr_t2.mid": file(GR, [efxParam(at, G_TYPE, 2)]),
    "gs_efx_gr_t3.mid": file(GR, [efxParam(at, G_TYPE, 3)]),
    "gs_efx_gr_t_rej.mid": file(GR, [efxParam(at, G_TYPE, 127)]),
    "gs_efx_gr_t3_rej.mid": thenReject(GR, G_TYPE, 3),
    // The pre delay (PreDly column): p5 is the default.
    "gs_efx_gr_p0.mid": file(GR, [efxParam(at, G_PRE, 0)]),
    "gs_efx_gr_p5.mid": file(GR, [efxParam(at, G_PRE, 5)]),
    "gs_efx_gr_p112.mid": file(GR, [efxParam(at, G_PRE, 112)]),
    "gs_efx_gr_p127.mid": file(GR, [efxParam(at, G_PRE, 127)]),
    // The gate time: 5 * (parameter + 1) ms, clamped inside the type at
    // parameter 99 (500 ms): g12 is the default, g99, g100 and g127 are one
    // render.
    "gs_efx_gr_g0.mid": file(GR, [efxParam(at, G_GATE, 0)]),
    "gs_efx_gr_g12.mid": file(GR, [efxParam(at, G_GATE, 12)]),
    "gs_efx_gr_g99.mid": file(GR, [efxParam(at, G_GATE, 99)]),
    "gs_efx_gr_g100.mid": file(GR, [efxParam(at, G_GATE, 100)]),
    "gs_efx_gr_g127.mid": file(GR, [efxParam(at, G_GATE, 127)]),
    // The balance: same wet / dry ramps as the Reverb, default 0x2a (42).
    "gs_efx_gr_b0.mid": file(GR, [efxParam(at, G_BAL, 0)]),
    "gs_efx_gr_b14.mid": file(GR, [efxParam(at, G_BAL, 14)]),
    "gs_efx_gr_b42.mid": file(GR, [efxParam(at, G_BAL, 42)]),
    "gs_efx_gr_b114.mid": file(GR, [efxParam(at, G_BAL, 114)]),
    "gs_efx_gr_b127.mid": file(GR, [efxParam(at, G_BAL, 127)]),
    // Dry only: neither the pattern nor the gate time can be heard.
    "gs_efx_gr_b0_t3.mid": file(GR, [efxParam(at, G_BAL, 0), efxParam(at + 1, G_TYPE, 3)]),
    "gs_efx_gr_b0_g0.mid": file(GR, [efxParam(at, G_BAL, 0), efxParam(at + 1, G_GATE, 0)]),
    // The shelf gains clamp at plus and minus 12 dB.
    "gs_efx_gr_low0.mid": file(GR, [efxParam(at, G_LOW, 0)]),
    "gs_efx_gr_low1.mid": file(GR, [efxParam(at, G_LOW, 1)]),
    "gs_efx_gr_high112.mid": file(GR, [efxParam(at, G_HIGH, 112)]),
    "gs_efx_gr_high127.mid": file(GR, [efxParam(at, G_HIGH, 127)]),
    // The output level gates the whole type (level 127 on its own for the
    // control pair below).
    "gs_efx_gr_mute.mid": file(GR, [efxParam(at, G_LEVEL, 0)]),
    "gs_efx_gr_mute_t3.mid": file(GR, [efxParam(at, G_LEVEL, 0), efxParam(at + 1, G_TYPE, 3)]),
    "gs_efx_gr_level127.mid": file(GR, [efxParam(at, G_LEVEL, 127)]),
    // Control source 1 on the balance (parameter 16): the default 0x2a has
    // room to move, a 0x7f does not.
    "gs_efx_gr_bal_on.mid": controlOn(GR, [], [[1, G_BAL, null]]),
    "gs_efx_gr_bal_off.mid": controlOff(GR, []),
    "gs_efx_gr_bal_top_on.mid": controlOn(GR, [efxParam(at, G_BAL, 127)], [[1, G_BAL, null]]),
    "gs_efx_gr_bal_top_off.mid": controlOff(GR, [efxParam(at, G_BAL, 127)]),
    // Control source 2 on the level (parameter 20): the default 0x70 has
    // room to move, a 0x7f does not.
    "gs_efx_gr_level_on.mid": controlOn(GR, [], [[2, G_LEVEL, null]]),
    "gs_efx_gr_level_off.mid": controlOff(GR, []),
    "gs_efx_gr_level_top_on.mid": controlOn(GR, [efxParam(at, G_LEVEL, 127)], [[2, G_LEVEL, null]]),
    "gs_efx_gr_level_top_off.mid": controlOff(GR, [efxParam(at, G_LEVEL, 127)])
};

const outDir = path.resolve(
    process.argv[2] ?? path.join(path.dirname(fileURLToPath(import.meta.url)), "efx_reverb")
);
await fs.mkdir(outDir, { recursive: true });
for (const [name, bytes] of Object.entries(files)) {
    await fs.writeFile(path.join(outDir, name), bytes);
    console.log(`${name} -> ${path.join(outDir, name)}`);
}
