#!/usr/bin/env node
/**
 * GS pitch shifter reproducers: 2Voice Pitch Shifter (01 60) and Fb P.Shifter
 * (01 61).
 *
 * Each file moves one parameter of one type, or removes one of the gains
 * around one block, so a difference between two renders — or between the two
 * engines — points at one mechanism.  The predictions below are what the md5
 * groups must show; they hold on the C side alone, and the same files run
 * through both engines measure the same mechanisms against upstream.
 *
 *   - the parameter limits reject a write instead of clamping it, and these
 *     two types are the first with minimums too: 2Voice refuses 127 and 0 on
 *     its coarse pitches (limits 76, minimums 40) and 5 on its mode, Fb
 *     refuses 127 and 0 on its coarse pitch and 5 on its mode; every refused
 *     write leaves the render at the defaults;
 *   - the fine pitch column is different: a write outside 14-114 is clamped,
 *     not refused, so a fine of 127 renders as 114 and a 0 as 14;
 *   - the cents sum clamps at -2400 and +1200: from a coarse of 40 the fine
 *     cannot go below (f14 stays -2400, the same render as the default fine),
 *     and from a coarse of 76 it cannot go above (f114 and f127 of both types
 *     are one render each, and equal to the bare coarse render only through
 *     the clamp);
 *   - the coarse pitch clamps to 40-76 inside the type after the control
 *     offset is added: at a coarse of 40 a depth-1 source can never move down
 *     (tv_coarseA_neg_on / _off render as the bare c40), and at 76 no source
 *     can move up (tv_coarseA_top_on renders as the bare c76);
 *   - what the program already has is the bare render: 2Voice's defaults are
 *     coarse A 0x47 fine A 0x3e mode 2 (128 ms window) level balance 0x40,
 *     output balance 0x30, EQ 0x40 / 0x40, level 0x5f, and each written back
 *     keeps the bare render (tv_ca71, tv_fineA62, tv_cb59, tv_fineB66, tv_m2,
 *     tv_ab64, tv_b48); Fb's are coarse 0x47 fine 0x40 feedback 0x54 pre
 *     delay 0x5f mode 2 pan 0x40 balance 0x40, high EQ 0x3a, level 0x7f;
 *   - 2Voice mixes its voices by the level balance: A on the dry side, B on
 *     the wet side, so B is exactly nothing up to 14 (tv_ab0 and tv_ab14 are
 *     one render, and B's coarse and pre delay cannot be heard under them),
 *     A is exactly nothing from 114 (tv_ab114, tv_ab127, and A's coarse and
 *     pan cannot be heard under them);
 *   - the output balance is the usual glue ramps: Fb's left is nothing up to
 *     (fb_b0 and fb_b14 one render; the loop still runs but its output is
 *     gated by the wet balance, so a full feedback under b0 is inaudible —
 *     fb_b0_fb113 renders as the bare b0), and its right is nothing from 114;
 *   - Fb's feedback clamps at -98 and +98 %: fb_fb0 and fb_fb15 are one
 *     render (-98 %, -0.96875), fb_fb16 the next step down (-96 %), fb_fb113
 *     and fb_fb127 one more (+0.96875), and a source at the top of the range
 *     lands on that group (fb_fb_top_on);
 *   - the window modes (64, 85.3, 128, 170.7, 256 ms) all sound different;
 *   - the EFX control sources, on the otherwise unused CCs 21 and 22: source
 *     1 moves 2Voice's coarse A (depth 8 halves the offset) and Fb's coarse,
 *     source 2 moves 2Voice's coarse B and Fb's feedback (which at the top of
 *     its range cannot move up);
 *   - the output level gates everything after it: level 0 on either type
 *     renders the same digital silence (tv_mute, tv_mute_b0, fb_mute,
 *     fb_mute_fb113 — the wet at zero starves the feedback loop too);
 *   - the shelf gains clamp at plus and minus 12 dB: low gain 0 and 1 of
 *     either type are one render, high gain 113 and 127 are one.
 *
 *   node make_efx_pitch_repro.mjs [outdir]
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

/** A sawtooth-ish chord: the shifter needs harmonics to hear the shift and
 *  the crossfade, and Fb's loop needs a long note to stack its passes. */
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

const TV = 0x0160;
const FB = 0x0161;
const THRU = 0x0000;

// 2Voice (DT1 a3 = index + 3): 1 coarse A, 2 fine A, 3 pre delay A, 4 pan A,
// 5 coarse B, 6 fine B, 7 pre delay B, 8 pan B, 9 mode, 10 level balance,
// 16 balance, 17 low gain, 18 high gain, 20 level.
const T_CA = 0;
const T_FA = 1;
const T_PD = 2;
const T_PAN = 3;
const T_CB = 4;
const T_FB = 5;
const T_PB = 6;
const T_PANB = 7;
const T_MODE = 8;
const T_AB = 9;
const T_BAL = 15;
const T_LOW = 16;
const T_HIGH = 17;
const T_LEVEL = 19;

// Fb P.Shifter: 1 coarse, 2 fine, 3 feedback, 4 pre delay, 5 mode, 6 pan,
// 16 balance, 17 low gain, 18 high gain, 20 level.
const F_CA = 0;
const F_FA = 1;
const F_FB = 2;
const F_PD = 3;
const F_MODE = 4;
const F_PAN = 5;
const F_BAL = 15;
const F_LOW = 16;
const F_HIGH = 17;
const F_LEVEL = 19;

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
    "gs_efx_tv_thru.mid": file(THRU, []),

    // ── 2Voice Pitch Shifter (01 60) ───────────────────────────────────────
    // Defaults: coarse A 0x47 fine A 0x3e pre delay 0 pan A 0x7f (right),
    // coarse B 0x3b fine B 0x42 pre delay 0 pan B 0 (left), mode 2 (128 ms),
    // level balance 0x40 (both voices at 127/128), output balance 0x30, EQ
    // 0x40 / 0x40, level 0x5f.
    "gs_efx_tv_base.mid": file(TV, []),
    // Writing the defaults back: same render.
    "gs_efx_tv_ca71.mid": file(TV, [efxParam(at, T_CA, 71)]),
    "gs_efx_tv_fineA62.mid": file(TV, [efxParam(at, T_FA, 62)]),
    "gs_efx_tv_cb59.mid": file(TV, [efxParam(at, T_CB, 59)]),
    "gs_efx_tv_fineB66.mid": file(TV, [efxParam(at, T_FB, 66)]),
    "gs_efx_tv_m2.mid": file(TV, [efxParam(at, T_MODE, 2)]),
    "gs_efx_tv_ab64.mid": file(TV, [efxParam(at, T_AB, 64)]),
    "gs_efx_tv_b48.mid": file(TV, [efxParam(at, T_BAL, 48)]),
    // The limits and minimums: the coarse pitches take 40-76, the mode 0-4;
    // a write outside is refused and the render stays at the defaults.
    "gs_efx_tv_c_rej.mid": file(TV, [efxParam(at, T_CA, 127)]),
    "gs_efx_tv_cmin_rej.mid": file(TV, [efxParam(at, T_CA, 0)]),
    "gs_efx_tv_cb_rej.mid": file(TV, [efxParam(at, T_CB, 127)]),
    "gs_efx_tv_cbmin_rej.mid": file(TV, [efxParam(at, T_CB, 0)]),
    "gs_efx_tv_m_rej.mid": file(TV, [efxParam(at, T_MODE, 127)]),
    "gs_efx_tv_ca60_then_rej.mid": thenReject(TV, T_CA, 60),
    "gs_efx_tv_ca60.mid": file(TV, [efxParam(at, T_CA, 60)]),
    // The fine column clamps at 14 and 114 at the write: a 0 or 127 changes
    // the sound like the clamped value, unlike the refused coarse writes.
    "gs_efx_tv_fine0.mid": file(TV, [efxParam(at, T_FA, 0)]),
    "gs_efx_tv_fine14.mid": file(TV, [efxParam(at, T_FA, 14)]),
    "gs_efx_tv_fine114.mid": file(TV, [efxParam(at, T_FA, 114)]),
    "gs_efx_tv_fine127.mid": file(TV, [efxParam(at, T_FA, 127)]),
    // The coarse pitch at its bottom (40 = -24 semitones): the cents clamp at
    // -2400 means the fine cannot go lower (f14 and f62 are one render), and
    // a depth-1 source can never move down.
    "gs_efx_tv_c40.mid": file(TV, [efxParam(at, T_CA, 40)]),
    "gs_efx_tv_c40_0rej.mid": file(TV, [efxParam(at, T_CA, 40), efxParam(at + 1, T_CA, 0)]),
    "gs_efx_tv_c40_f14.mid": file(TV, [efxParam(at, T_CA, 40), efxParam(at + 1, T_FA, 14)]),
    "gs_efx_tv_c40_f64.mid": file(TV, [efxParam(at, T_CA, 40), efxParam(at + 1, T_FA, 64)]),
    "gs_efx_tv_coarseA_neg_on.mid": controlOn(TV, [efxParam(at, T_CA, 40)], [[1, T_CA, null]], 1),
    "gs_efx_tv_coarseA_neg_off.mid": controlOff(TV, [efxParam(at, T_CA, 40)]),
    // The coarse pitch at its top (76 = +12 semitones): the cents clamp at
    // +1200 means the fine cannot go higher (f114 and f127 are one render),
    // and no source can move up (the top pair renders as the bare 76).
    "gs_efx_tv_c76.mid": file(TV, [efxParam(at, T_CA, 76)]),
    "gs_efx_tv_c76_127rej.mid": thenReject(TV, T_CA, 76),
    "gs_efx_tv_c76_f114.mid": file(TV, [efxParam(at, T_CA, 76), efxParam(at + 1, T_FA, 114)]),
    "gs_efx_tv_c76_f127.mid": file(TV, [efxParam(at, T_CA, 76), efxParam(at + 1, T_FA, 127)]),
    "gs_efx_tv_coarseA_top_on.mid": controlOn(TV, [efxParam(at, T_CA, 76)], [[1, T_CA, null]]),
    "gs_efx_tv_coarseA_top_off.mid": controlOff(TV, [efxParam(at, T_CA, 76)]),
    // The window modes: 64, 85.3, 128, 170.7 and 256 ms, all different.
    "gs_efx_tv_m0.mid": file(TV, [efxParam(at, T_MODE, 0)]),
    "gs_efx_tv_m1.mid": file(TV, [efxParam(at, T_MODE, 1)]),
    "gs_efx_tv_m3.mid": file(TV, [efxParam(at, T_MODE, 3)]),
    "gs_efx_tv_m4.mid": file(TV, [efxParam(at, T_MODE, 4)]),
    // Voice B at its top: the same clamp on the other voice.
    "gs_efx_tv_cb76.mid": file(TV, [efxParam(at, T_CB, 76)]),
    "gs_efx_tv_coarseB_top_on.mid": controlOn(TV, [efxParam(at, T_CB, 76)], [[2, T_CB, null]]),
    "gs_efx_tv_coarseB_top_off.mid": controlOff(TV, [efxParam(at, T_CB, 76)]),
    // The level balance: A on the dry side, B on the wet side.  B is exactly
    // nothing up to 14, so B's own pitch and pre delay cannot be heard; A is
    // exactly nothing from 114, so A's cannot be.
    "gs_efx_tv_ab0.mid": file(TV, [efxParam(at, T_AB, 0)]),
    "gs_efx_tv_ab14.mid": file(TV, [efxParam(at, T_AB, 14)]),
    "gs_efx_tv_ab0_cB40.mid": file(TV, [efxParam(at, T_AB, 0), efxParam(at + 1, T_CB, 40)]),
    "gs_efx_tv_ab0_pB112.mid": file(TV, [efxParam(at, T_AB, 0), efxParam(at + 1, T_PB, 112)]),
    "gs_efx_tv_ab114.mid": file(TV, [efxParam(at, T_AB, 114)]),
    "gs_efx_tv_ab127.mid": file(TV, [efxParam(at, T_AB, 127)]),
    "gs_efx_tv_ab127_cA40.mid": file(TV, [efxParam(at, T_AB, 127), efxParam(at + 1, T_CA, 40)]),
    "gs_efx_tv_ab127_panA0.mid": file(TV, [efxParam(at, T_AB, 127), efxParam(at + 1, T_PAN, 0)]),
    // The output balance: one side exactly nothing at the ends, and the
    // other side's parameters stay audible there.
    "gs_efx_tv_b0.mid": file(TV, [efxParam(at, T_BAL, 0)]),
    "gs_efx_tv_b14.mid": file(TV, [efxParam(at, T_BAL, 14)]),
    "gs_efx_tv_b0_m0.mid": file(TV, [efxParam(at, T_BAL, 0), efxParam(at + 1, T_MODE, 0)]),
    "gs_efx_tv_b0_cA40.mid": file(TV, [efxParam(at, T_BAL, 0), efxParam(at + 1, T_CA, 40)]),
    "gs_efx_tv_b114.mid": file(TV, [efxParam(at, T_BAL, 114)]),
    "gs_efx_tv_b127.mid": file(TV, [efxParam(at, T_BAL, 127)]),
    "gs_efx_tv_b64.mid": file(TV, [efxParam(at, T_BAL, 64)]),
    // The shelf gains clamp at plus and minus 12 dB.
    "gs_efx_tv_low0.mid": file(TV, [efxParam(at, T_LOW, 0)]),
    "gs_efx_tv_low1.mid": file(TV, [efxParam(at, T_LOW, 1)]),
    "gs_efx_tv_high113.mid": file(TV, [efxParam(at, T_HIGH, 113)]),
    "gs_efx_tv_high127.mid": file(TV, [efxParam(at, T_HIGH, 127)]),
    // The output level gates the whole type.
    "gs_efx_tv_mute.mid": file(TV, [efxParam(at, T_LEVEL, 0)]),
    "gs_efx_tv_mute_b0.mid": file(TV, [efxParam(at, T_LEVEL, 0), efxParam(at + 1, T_BAL, 0)]),
    // Control source 1 on coarse A (parameter 1): the default 0x47 has room
    // to move, depth 8 halves the offset; source 2 on coarse B (parameter 5).
    "gs_efx_tv_ca_on.mid": controlOn(TV, [], [[1, T_CA, null]]),
    "gs_efx_tv_ca_off.mid": controlOff(TV, []),
    "gs_efx_tv_ca_depth8_on.mid": controlOn(TV, [], [[1, T_CA, null]], 8),
    "gs_efx_tv_cb_on.mid": controlOn(TV, [], [[2, T_CB, null]]),
    "gs_efx_tv_cb_off.mid": controlOff(TV, []),

    // ── Fb P.Shifter (01 61) ───────────────────────────────────────────────
    // Defaults: coarse 0x47 fine 0x40 feedback 0x54 (+40 %, 51/128), pre
    // delay 0x5f (75 ms), mode 2 (128 ms), pan 0x40 (center, 94/128 per
    // side), output balance 0x40, EQ 0x40 / 0x3a, level 0x7f.
    "gs_efx_fb_base.mid": file(FB, []),
    // Writing the defaults back: same render.
    "gs_efx_fb_c71.mid": file(FB, [efxParam(at, F_CA, 71)]),
    "gs_efx_fb_fine64.mid": file(FB, [efxParam(at, F_FA, 64)]),
    "gs_efx_fb_fb84.mid": file(FB, [efxParam(at, F_FB, 84)]),
    "gs_efx_fb_p95.mid": file(FB, [efxParam(at, F_PD, 95)]),
    "gs_efx_fb_m2.mid": file(FB, [efxParam(at, F_MODE, 2)]),
    "gs_efx_fb_pan64.mid": file(FB, [efxParam(at, F_PAN, 64)]),
    "gs_efx_fb_b64.mid": file(FB, [efxParam(at, F_BAL, 64)]),
    // The limits and the minimum: coarse 40-76, mode 0-4; refused writes
    // leave the render at the defaults.
    "gs_efx_fb_c_rej.mid": file(FB, [efxParam(at, F_CA, 127)]),
    "gs_efx_fb_cmin_rej.mid": file(FB, [efxParam(at, F_CA, 0)]),
    "gs_efx_fb_m_rej.mid": file(FB, [efxParam(at, F_MODE, 127)]),
    "gs_efx_fb_c60_then_rej.mid": thenReject(FB, F_CA, 60),
    "gs_efx_fb_c60.mid": file(FB, [efxParam(at, F_CA, 60)]),
    // The fine column clamps at 14 and 114 at the write.
    "gs_efx_fb_fine0.mid": file(FB, [efxParam(at, F_FA, 0)]),
    "gs_efx_fb_fine14.mid": file(FB, [efxParam(at, F_FA, 14)]),
    "gs_efx_fb_fine114.mid": file(FB, [efxParam(at, F_FA, 114)]),
    "gs_efx_fb_fine127.mid": file(FB, [efxParam(at, F_FA, 127)]),
    // The coarse pitch at its bottom: the cents clamp at -2400 means the
    // default fine (64, 0 cents) is already there, and a depth-1 source
    // cannot move down.
    "gs_efx_fb_c40.mid": file(FB, [efxParam(at, F_CA, 40)]),
    "gs_efx_fb_c40_0rej.mid": file(FB, [efxParam(at, F_CA, 40), efxParam(at + 1, F_CA, 0)]),
    "gs_efx_fb_c40_f14.mid": file(FB, [efxParam(at, F_CA, 40), efxParam(at + 1, F_FA, 14)]),
    "gs_efx_fb_neg_on.mid": controlOn(FB, [efxParam(at, F_CA, 40)], [[1, F_CA, null]], 1),
    "gs_efx_fb_neg_off.mid": controlOff(FB, [efxParam(at, F_CA, 40)]),
    // The coarse pitch at its top: +1200 cents exactly, the fine cannot go
    // above it, and no source can move up.
    "gs_efx_fb_c76.mid": file(FB, [efxParam(at, F_CA, 76)]),
    "gs_efx_fb_c76_127rej.mid": thenReject(FB, F_CA, 76),
    "gs_efx_fb_c76_f114.mid": file(FB, [efxParam(at, F_CA, 76), efxParam(at + 1, F_FA, 114)]),
    "gs_efx_fb_c76_f127.mid": file(FB, [efxParam(at, F_CA, 76), efxParam(at + 1, F_FA, 127)]),
    "gs_efx_fb_coarse_top_on.mid": controlOn(FB, [efxParam(at, F_CA, 76)], [[1, F_CA, null]]),
    "gs_efx_fb_coarse_top_off.mid": controlOff(FB, [efxParam(at, F_CA, 76)]),
    // The feedback: clamped at -98 and +98 %; fb64 is exactly nothing (the
    // loop hears only the input).
    "gs_efx_fb_fb0.mid": file(FB, [efxParam(at, F_FB, 0)]),
    "gs_efx_fb_fb15.mid": file(FB, [efxParam(at, F_FB, 15)]),
    "gs_efx_fb_fb16.mid": file(FB, [efxParam(at, F_FB, 16)]),
    "gs_efx_fb_fb64.mid": file(FB, [efxParam(at, F_FB, 64)]),
    "gs_efx_fb_fb113.mid": file(FB, [efxParam(at, F_FB, 113)]),
    "gs_efx_fb_fb127.mid": file(FB, [efxParam(at, F_FB, 127)]),
    // Control source 2 on the feedback (parameter 3): the default 0x54 has
    // room to move, 0x7f does not.
    "gs_efx_fb_fbctrl_on.mid": controlOn(FB, [], [[2, F_FB, null]]),
    "gs_efx_fb_fbctrl_off.mid": controlOff(FB, []),
    "gs_efx_fb_fb_top_on.mid": controlOn(FB, [efxParam(at, F_FB, 113)], [[2, F_FB, null]]),
    "gs_efx_fb_fb_top_off.mid": controlOff(FB, [efxParam(at, F_FB, 113)]),
    // The pre delay (PreDly column) and the window modes.
    "gs_efx_fb_p0.mid": file(FB, [efxParam(at, F_PD, 0)]),
    "gs_efx_fb_p112.mid": file(FB, [efxParam(at, F_PD, 112)]),
    "gs_efx_fb_p127.mid": file(FB, [efxParam(at, F_PD, 127)]),
    "gs_efx_fb_m0.mid": file(FB, [efxParam(at, F_MODE, 0)]),
    "gs_efx_fb_m1.mid": file(FB, [efxParam(at, F_MODE, 1)]),
    "gs_efx_fb_m3.mid": file(FB, [efxParam(at, F_MODE, 3)]),
    "gs_efx_fb_m4.mid": file(FB, [efxParam(at, F_MODE, 4)]),
    // The pan: the voice, dry and wet together, to one side.
    "gs_efx_fb_pan0.mid": file(FB, [efxParam(at, F_PAN, 0)]),
    "gs_efx_fb_pan127.mid": file(FB, [efxParam(at, F_PAN, 127)]),
    // The output balance: one side exactly nothing at the ends; the loop
    // keeps running under either, but its output is inaudible there, so a
    // clamped feedback under b0 renders as the bare b0.
    "gs_efx_fb_b0.mid": file(FB, [efxParam(at, F_BAL, 0)]),
    "gs_efx_fb_b14.mid": file(FB, [efxParam(at, F_BAL, 14)]),
    "gs_efx_fb_b0_fb113.mid": file(FB, [efxParam(at, F_BAL, 0), efxParam(at + 1, F_FB, 113)]),
    "gs_efx_fb_b114.mid": file(FB, [efxParam(at, F_BAL, 114)]),
    "gs_efx_fb_b127.mid": file(FB, [efxParam(at, F_BAL, 127)]),
    // The shelf gains clamp at plus and minus 12 dB.
    "gs_efx_fb_low0.mid": file(FB, [efxParam(at, F_LOW, 0)]),
    "gs_efx_fb_low1.mid": file(FB, [efxParam(at, F_LOW, 1)]),
    "gs_efx_fb_high113.mid": file(FB, [efxParam(at, F_HIGH, 113)]),
    "gs_efx_fb_high127.mid": file(FB, [efxParam(at, F_HIGH, 127)]),
    // The output level gates the whole type; at zero the loop is starved
    // (fb 113 with no output makes no sound).
    "gs_efx_fb_mute.mid": file(FB, [efxParam(at, F_LEVEL, 0)]),
    "gs_efx_fb_mute_fb113.mid": file(FB, [efxParam(at, F_LEVEL, 0), efxParam(at + 1, F_FB, 113)]),
    // Control source 1 on the coarse pitch (parameter 1).
    "gs_efx_fb_coarse_on.mid": controlOn(FB, [], [[1, F_CA, null]]),
    "gs_efx_fb_coarse_off.mid": controlOff(FB, [])
};

const outDir = path.resolve(
    process.argv[2] ?? path.join(path.dirname(fileURLToPath(import.meta.url)), "efx_pitch")
);
await fs.mkdir(outDir, { recursive: true });
for (const [name, bytes] of Object.entries(files)) {
    await fs.writeFile(path.join(outDir, name), bytes);
    console.log(`${name} -> ${path.join(outDir, name)}`);
}
