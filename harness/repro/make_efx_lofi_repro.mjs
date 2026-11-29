#!/usr/bin/env node
/**
 * GS lo-fi reproducers: Lo-Fi 1 (01 72) and Lo-Fi 2 (01 73).
 *
 * Each file moves one parameter of one type, or removes one of the gains
 * around one block, so a difference between two renders — or between the two
 * engines — points at one mechanism.  The predictions below are what the md5
 * groups must show; they hold on the C side alone, and the same files run
 * through both engines measure the same mechanisms against upstream.
 *
 *   - the parameter limits reject a write instead of clamping it, so a 127
 *     leaves the previous value standing: Lo-Fi 1's pre filter (limit 5),
 *     lo-fi type (8) and post filter (5) all render as the bare file when fed
 *     127, and Lo-Fi 1 with its type set to 8 and then fed 127 renders as 8;
 *     Lo-Fi 2 rejects 127 on its type (5), filter type (2), white/pink select
 *     (1), disc type (3), hum type (1) and mono/stereo (1), and renders a disc
 *     type of 3 then a 127 as 3;
 *   - what the program already has is the bare render: Lo-Fi 1's defaults are
 *     pre filter 1, type 5, post filter 1 and balance 0x7f, Lo-Fi 2's are type
 *     1, filter type 1 (the low pass), disc type 0, hum type 0, pink noise, a
 *     stereo pair and balance 0x7f, and all of those written back keep the
 *     bare render;
 *   - a balance is the pan law here (glue's panLeft / panRight), not the
 *     modulation ramp: at 0 the effect is fully dry and the wet side is
 *     multiplied by exactly nothing, so Lo-Fi 1's pre filter, lo-fi type and
 *     post filter cannot be heard (one render for all of them), and Lo-Fi 2's
 *     shaper type, filter type, cutoff and every noise level cannot either;
 *   - the dry path bypasses the effect body: Lo-Fi 1's dry side is the
 *     input's DC blocker held for the quantizer's latency, Lo-Fi 2's is the
 *     same before its shaper, which is why a balance at 0 still sounds;
 *   - the output level gates everything after it: with parameter 20 at 0 both
 *     types render the same digital silence as each other, and no other
 *     parameter of either can move that;
 *   - the radio (Lo-Fi 2's detune, parameter 4) only modulates from 125 up, as
 *     on the SC-88Pro: detune 124 and 125 are different renders, and with the
 *     detune at its 0 default the radio noise level (parameter 5) cannot be
 *     heard at all, at 0 or at 127;
 *   - a noise source whose level is 0 states nothing: Lo-Fi 2's white/pink
 *     select, disc type and hum type are all bit-identical to the bare render
 *     while their levels (8, 11, 14) stay at 0, and with a level up the pink /
 *     white select and the disc type do move it;
 *   - the mono / stereo switch (parameter 15) decides whether the pan
 *     (parameter 19) does anything: in stereo, which is the default, pan 0 and
 *     pan 0x7f both render as the bare file, and in mono pan 0 leaves the
 *     right channel silent and 0x7f the left one; Lo-Fi 1 is mono-built and
 *     always pans, so its pan 0 / 0x7f do the same;
 *   - the shelf gains clamp at plus and minus 12 dB, so Lo-Fi 1's low gain at
 *     0 and at 1 are one render and its high gain at 0x70 and 0x7f are one;
 *   - the EFX control sources, on the otherwise unused CCs 21 and 22: source 1
 *     moves Lo-Fi 1's balance and Lo-Fi 2's detune, source 2 Lo-Fi 1's pan and
 *     Lo-Fi 2's balance;
 *   - the control offset is added and clamped, not wrapped, so a source at the
 *     top of a parameter's range cannot move it up: Lo-Fi 1's balance at 0x7f
 *     and Lo-Fi 2's balance at 0x7f stay put under a full-depth source, and a
 *     depth of 1 makes the offset minus the controller value, which from a
 *     balance or a detune of 0 can never move either.
 *
 *   node make_efx_lofi_repro.mjs [outdir]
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

/** A sustained chord with harmonics enough for a quantizer, a shaper or a
 *  noise source to be audible, long enough for a line to settle. */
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

const LF1 = 0x0172;
const LF2 = 0x0173;
const THRU = 0x0000;

// Lo-Fi 1 (DT1 a3 = index + 3): 1 pre filter, 2 lo-fi type, 3 post filter,
// 16 balance, 17 low gain, 18 high gain, 19 pan, 20 level.
const L1_PRE = 0;
const L1_TYPE = 1;
const L1_POST = 2;
const L1_BAL = 15;
const L1_LOW = 16;
const L1_HIGH = 17;
const L1_PAN = 18;
const L1_LEVEL = 19;

// Lo-Fi 2: 1 lo-fi type, 2 filter type, 3 cutoff, 4 radio detune, 5 radio
// noise level, 6 white/pink, 7 white low pass, 8 white level, 9 disc type,
// 10 disc low pass, 11 disc level, 12 hum type, 13 hum low pass, 14 hum
// level, 15 mono/stereo, 16 balance, 17 low gain, 18 high gain, 19 pan (mono
// only), 20 level.
const L2_TYPE = 0;
const L2_FILT = 1;
const L2_CUT = 2;
const L2_DET = 3;
const L2_RNOISE = 4;
const L2_PINK = 5;
const L2_WLP = 6;
const L2_WLEVEL = 7;
const L2_DISC = 8;
const L2_DISCLP = 9;
const L2_DISCLEVEL = 10;
const L2_HUM = 11;
const L2_HUMLP = 12;
const L2_HUMLEVEL = 13;
const L2_STEREO = 14;
const L2_BAL = 15;
const L2_LOW = 16;
const L2_HIGH = 17;
const L2_PAN = 18;
const L2_LEVEL = 19;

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
    "gs_efx_lf_thru.mid": file(THRU, []),

    // ── Lo-Fi 1 (01 72) ────────────────────────────────────────────────────
    // Defaults: pre filter 1 (the compressor, no low pass), lo-fi type 5,
    // post filter 1 (the first post stage), balance 0x7f, EQ 0x40 / 0x40,
    // pan 0x40, level 0x7f.
    "gs_efx_lf1_base.mid": file(LF1, []),
    // The pre filter (1-6): 1 is the compressor alone, 0 bypasses it and runs
    // the dry line straight into the quantizer, 2 and 4 add the 4 kHz low
    // pass, 6 the 7.94 gain.
    "gs_efx_lf1_pre0.mid": file(LF1, [efxParam(at, L1_PRE, 0)]),
    "gs_efx_lf1_pre1.mid": file(LF1, [efxParam(at, L1_PRE, 1)]),
    "gs_efx_lf1_pre2.mid": file(LF1, [efxParam(at, L1_PRE, 2)]),
    "gs_efx_lf1_pre4.mid": file(LF1, [efxParam(at, L1_PRE, 4)]),
    "gs_efx_lf1_pre5.mid": file(LF1, [efxParam(at, L1_PRE, 5)]),
    "gs_efx_lf1_pre_rej.mid": file(LF1, [efxParam(at, L1_PRE, 127)]),
    "gs_efx_lf1_pre5_rej.mid": thenReject(LF1, L1_PRE, 5),
    // The lo-fi type (1-9): the bits and the sample rate of the quantizer,
    // with the hold in between.
    "gs_efx_lf1_t0.mid": file(LF1, [efxParam(at, L1_TYPE, 0)]),
    "gs_efx_lf1_t5.mid": file(LF1, [efxParam(at, L1_TYPE, 5)]),
    "gs_efx_lf1_t8.mid": file(LF1, [efxParam(at, L1_TYPE, 8)]),
    "gs_efx_lf1_t_rej.mid": file(LF1, [efxParam(at, L1_TYPE, 127)]),
    "gs_efx_lf1_t8_rej.mid": thenReject(LF1, L1_TYPE, 8),
    // The post filter: 0 is no post stage at all, 1 (the default) the first
    // high pass and 1 kHz dip, 6 the widest dip.
    "gs_efx_lf1_p0.mid": file(LF1, [efxParam(at, L1_POST, 0)]),
    "gs_efx_lf1_p1.mid": file(LF1, [efxParam(at, L1_POST, 1)]),
    "gs_efx_lf1_p2.mid": file(LF1, [efxParam(at, L1_POST, 2)]),
    "gs_efx_lf1_p3.mid": file(LF1, [efxParam(at, L1_POST, 3)]),
    "gs_efx_lf1_p5.mid": file(LF1, [efxParam(at, L1_POST, 5)]),
    "gs_efx_lf1_p_rej.mid": file(LF1, [efxParam(at, L1_POST, 127)]),
    // The balance is the pan law: 0 is dry only, and the dry line is the
    // input's DC blocker, so nothing inside the effect can be heard.
    "gs_efx_lf1_b0.mid": file(LF1, [efxParam(at, L1_BAL, 0)]),
    "gs_efx_lf1_b0_pre5.mid": file(LF1, [
        efxParam(at, L1_BAL, 0), efxParam(at + 1, L1_PRE, 5)
    ]),
    "gs_efx_lf1_b0_t0.mid": file(LF1, [
        efxParam(at, L1_BAL, 0), efxParam(at + 1, L1_TYPE, 0)
    ]),
    "gs_efx_lf1_b0_p5.mid": file(LF1, [
        efxParam(at, L1_BAL, 0), efxParam(at + 1, L1_POST, 5)
    ]),
    "gs_efx_lf1_b64.mid": file(LF1, [efxParam(at, L1_BAL, 64)]),
    "gs_efx_lf1_b127.mid": file(LF1, [efxParam(at, L1_BAL, 127)]),
    // The EQ corners are clamped at plus and minus 12 dB, so the two ends of
    // the range are the same gain.
    "gs_efx_lf1_low0.mid": file(LF1, [efxParam(at, L1_LOW, 0)]),
    "gs_efx_lf1_low1.mid": file(LF1, [efxParam(at, L1_LOW, 1)]),
    "gs_efx_lf1_high112.mid": file(LF1, [efxParam(at, L1_HIGH, 112)]),
    "gs_efx_lf1_high127.mid": file(LF1, [efxParam(at, L1_HIGH, 127)]),
    // The pan puts the mono body on one side: 0 is left, and the right gain
    // is exactly nothing.
    "gs_efx_lf1_pan0.mid": file(LF1, [efxParam(at, L1_PAN, 0)]),
    "gs_efx_lf1_pan127.mid": file(LF1, [efxParam(at, L1_PAN, 127)]),
    // The output level gates the whole type.
    "gs_efx_lf1_mute.mid": file(LF1, [efxParam(at, L1_LEVEL, 0)]),
    "gs_efx_lf1_mute_t8.mid": file(LF1, [
        efxParam(at, L1_LEVEL, 0), efxParam(at + 1, L1_TYPE, 8)
    ]),
    "gs_efx_lf1_mute_pan0.mid": file(LF1, [
        efxParam(at, L1_LEVEL, 0), efxParam(at + 1, L1_PAN, 0)
    ]),
    // Control source 2 on the pan (parameter 19), source 1 on the balance
    // (parameter 16).
    "gs_efx_lf1_pan_on.mid": controlOn(LF1, [], [[2, L1_PAN, null]]),
    "gs_efx_lf1_pan_off.mid": controlOff(LF1, []),
    // At 0x7f the balance is at the top of its range, so an added offset
    // cannot move it; at 64 the same source can.
    "gs_efx_lf1_bal_top_on.mid": controlOn(LF1, [], [[1, L1_BAL, null]]),
    "gs_efx_lf1_bal_top_off.mid": controlOff(LF1, []),
    "gs_efx_lf1_bal64_on.mid": controlOn(LF1, [], [[1, L1_BAL, 64]]),
    "gs_efx_lf1_bal64_off.mid": controlOff(LF1, [efxParam(at, L1_BAL, 64)]),
    // At depth 1 the offset is minus the controller value, so from a balance
    // of 0 it can never move.
    "gs_efx_lf1_neg_on.mid": controlOn(LF1, [efxParam(at, L1_BAL, 0)], [[1, L1_BAL, null]], 1),
    "gs_efx_lf1_neg_off.mid": controlOff(LF1, [efxParam(at, L1_BAL, 0)]),

    // ── Lo-Fi 2 (01 73) ────────────────────────────────────────────────────
    // Defaults: type 1 (linear), filter type 1 (the low pass) at cutoff 0x24,
    // detune 0, radio noise 0x40, pink noise with its low pass at 0x7f and its
    // level at 0, disc type 0 and hum type 0 with their low passes at 0x7f and
    // their levels at 0, stereo, balance 0x7f, EQ 0x40 / 0x40, pan 0x40,
    // level 0x7f.
    "gs_efx_lf2_base.mid": file(LF2, []),
    // The shaper per Lo-Fi type (1-6), a x + b saturate(4 x abs(x)) +
    // c saturate(16 x^3) with the pair of hardware columns.
    "gs_efx_lf2_t0.mid": file(LF2, [efxParam(at, L2_TYPE, 0)]),
    "gs_efx_lf2_t1.mid": file(LF2, [efxParam(at, L2_TYPE, 1)]),
    "gs_efx_lf2_t2.mid": file(LF2, [efxParam(at, L2_TYPE, 2)]),
    "gs_efx_lf2_t5.mid": file(LF2, [efxParam(at, L2_TYPE, 5)]),
    "gs_efx_lf2_t_rej.mid": file(LF2, [efxParam(at, L2_TYPE, 127)]),
    // The filter type (off, low pass, high pass) over the Cut column.
    "gs_efx_lf2_f0.mid": file(LF2, [efxParam(at, L2_FILT, 0)]),
    "gs_efx_lf2_f1.mid": file(LF2, [efxParam(at, L2_FILT, 1)]),
    "gs_efx_lf2_f2.mid": file(LF2, [efxParam(at, L2_FILT, 2)]),
    "gs_efx_lf2_f_rej.mid": file(LF2, [efxParam(at, L2_FILT, 127)]),
    "gs_efx_lf2_cut0.mid": file(LF2, [efxParam(at, L2_CUT, 0)]),
    "gs_efx_lf2_cut127.mid": file(LF2, [efxParam(at, L2_CUT, 127)]),
    // The radio: the SC-88Pro only modulates from detune 125, and the detune
    // itself fades the signal out.  Its noise level does nothing while the
    // radio is off.
    "gs_efx_lf2_d124.mid": file(LF2, [efxParam(at, L2_DET, 124)]),
    "gs_efx_lf2_d125.mid": file(LF2, [efxParam(at, L2_DET, 125)]),
    "gs_efx_lf2_d127.mid": file(LF2, [efxParam(at, L2_DET, 127)]),
    "gs_efx_lf2_rn0.mid": file(LF2, [efxParam(at, L2_RNOISE, 0)]),
    "gs_efx_lf2_rn127.mid": file(LF2, [efxParam(at, L2_RNOISE, 127)]),
    "gs_efx_lf2_d127_rn0.mid": file(LF2, [
        efxParam(at, L2_DET, 127), efxParam(at + 1, L2_RNOISE, 0)
    ]),
    "gs_efx_lf2_d127_rn127.mid": file(LF2, [
        efxParam(at, L2_DET, 127), efxParam(at + 1, L2_RNOISE, 127)
    ]),
    // The white / pink select, the disc type and the hum type, all with their
    // levels still at 0: nothing to hear.
    "gs_efx_lf2_ws0.mid": file(LF2, [efxParam(at, L2_PINK, 0)]),
    "gs_efx_lf2_ws_rej.mid": file(LF2, [efxParam(at, L2_PINK, 127)]),
    "gs_efx_lf2_disc3.mid": file(LF2, [efxParam(at, L2_DISC, 3)]),
    "gs_efx_lf2_disc_rej.mid": file(LF2, [efxParam(at, L2_DISC, 127)]),
    "gs_efx_lf2_hum1.mid": file(LF2, [efxParam(at, L2_HUM, 1)]),
    "gs_efx_lf2_hum_rej.mid": file(LF2, [efxParam(at, L2_HUM, 127)]),
    // With the levels up, the select and the types move the render.
    "gs_efx_lf2_w_pink.mid": file(LF2, [efxParam(at, L2_WLEVEL, 127)]),
    "gs_efx_lf2_w_white.mid": file(LF2, [
        efxParam(at, L2_WLEVEL, 127), efxParam(at + 1, L2_PINK, 0)
    ]),
    "gs_efx_lf2_w_wl0.mid": file(LF2, [
        efxParam(at, L2_WLEVEL, 127), efxParam(at + 1, L2_WLP, 0)
    ]),
    "gs_efx_lf2_d0.mid": file(LF2, [efxParam(at, L2_DISCLEVEL, 127)]),
    "gs_efx_lf2_d3.mid": file(LF2, [
        efxParam(at, L2_DISCLEVEL, 127), efxParam(at + 1, L2_DISC, 3)
    ]),
    "gs_efx_lf2_d3_rej.mid": file(LF2, [
        efxParam(at, L2_DISCLEVEL, 127), efxParam(at + 1, L2_DISC, 3),
        efxParam(at + 2, L2_DISC, 127)
    ]),
    "gs_efx_lf2_h0.mid": file(LF2, [efxParam(at, L2_HUMLEVEL, 127)]),
    "gs_efx_lf2_h1.mid": file(LF2, [
        efxParam(at, L2_HUMLEVEL, 127), efxParam(at + 1, L2_HUM, 1)
    ]),
    // The mono / stereo switch, and the pan that only the mono path uses.
    "gs_efx_lf2_st1.mid": file(LF2, [efxParam(at, L2_STEREO, 1)]),
    "gs_efx_lf2_st0.mid": file(LF2, [efxParam(at, L2_STEREO, 0)]),
    "gs_efx_lf2_st_rej.mid": file(LF2, [efxParam(at, L2_STEREO, 127)]),
    "gs_efx_lf2_pan0.mid": file(LF2, [efxParam(at, L2_PAN, 0)]),
    "gs_efx_lf2_pan127.mid": file(LF2, [efxParam(at, L2_PAN, 127)]),
    "gs_efx_lf2_mono_pan0.mid": file(LF2, [
        efxParam(at, L2_STEREO, 0), efxParam(at + 1, L2_PAN, 0)
    ]),
    "gs_efx_lf2_mono_pan127.mid": file(LF2, [
        efxParam(at, L2_STEREO, 0), efxParam(at + 1, L2_PAN, 127)
    ]),
    // The balance again: at 0 the dry side is the shaper's own DC blocker, so
    // neither the shaper, its filter nor the noise sources can be heard.
    "gs_efx_lf2_b0.mid": file(LF2, [efxParam(at, L2_BAL, 0)]),
    "gs_efx_lf2_b0_t5.mid": file(LF2, [
        efxParam(at, L2_BAL, 0), efxParam(at + 1, L2_TYPE, 5)
    ]),
    "gs_efx_lf2_b0_f2.mid": file(LF2, [
        efxParam(at, L2_BAL, 0), efxParam(at + 1, L2_FILT, 2)
    ]),
    "gs_efx_lf2_b0_w127.mid": file(LF2, [
        efxParam(at, L2_BAL, 0), efxParam(at + 1, L2_WLEVEL, 127)
    ]),
    "gs_efx_lf2_b64.mid": file(LF2, [efxParam(at, L2_BAL, 64)]),
    "gs_efx_lf2_b127.mid": file(LF2, [efxParam(at, L2_BAL, 127)]),
    "gs_efx_lf2_mute.mid": file(LF2, [efxParam(at, L2_LEVEL, 0)]),
    "gs_efx_lf2_mute_t5.mid": file(LF2, [
        efxParam(at, L2_LEVEL, 0), efxParam(at + 1, L2_TYPE, 5)
    ]),
    "gs_efx_lf2_mute_d127.mid": file(LF2, [
        efxParam(at, L2_LEVEL, 0), efxParam(at + 1, L2_DET, 127)
    ]),
    // Control source 1 on the detune (parameter 4) walks the radio through
    // its 125 threshold; source 2 is the balance (parameter 16).
    "gs_efx_lf2_det_on.mid": controlOn(LF2, [], [[1, L2_DET, null]]),
    "gs_efx_lf2_det_off.mid": controlOff(LF2, []),
    "gs_efx_lf2_bal_top_on.mid": controlOn(LF2, [], [[2, L2_BAL, null]]),
    "gs_efx_lf2_bal_top_off.mid": controlOff(LF2, []),
    "gs_efx_lf2_bal64_on.mid": controlOn(LF2, [], [[2, L2_BAL, 64]]),
    "gs_efx_lf2_bal64_off.mid": controlOff(LF2, [efxParam(at, L2_BAL, 64)]),
    "gs_efx_lf2_neg_on.mid": controlOn(LF2, [], [[1, L2_DET, null]], 1),
    "gs_efx_lf2_neg_off.mid": controlOff(LF2, [])
};

const outDir = path.resolve(
    process.argv[2] ?? path.join(path.dirname(fileURLToPath(import.meta.url)), "efx_lofi")
);
await fs.mkdir(outDir, { recursive: true });
for (const [name, bytes] of Object.entries(files)) {
    await fs.writeFile(path.join(outDir, name), bytes);
    console.log(`${name} -> ${path.join(outDir, name)}`);
}
