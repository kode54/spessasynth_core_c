#!/usr/bin/env node
/**
 * GS parallel-combination reproducers: Chorus/Delay (11 00), Flanger/Delay
 * (11 01), Chorus/Flanger (11 02), OD1/OD2 (11 03), OD/Rotary (11 04),
 * OD/Phaser (11 05), OD/AutoWah (11 06), PH/Rotary (11 07), PH/AutoWah (11 08).
 *
 * Each file moves one parameter of one stage of one combination, or removes one
 * of the gains around a stage, so a difference between two renders — or between
 * the two engines — points at one mechanism.  The predictions below are what the
 * md5 groups must show; they hold on the C side alone, and the same files run
 * through both engines measure the same mechanisms against upstream.
 *
 *   - the parameter limits reject a write instead of clamping it, so a write of
 *     127 to a two-way or four-way parameter leaves the previous value in place:
 *     OD1/OD2 with its drive type set to DS and then fed 127 renders as DS, and
 *     a bare 127 renders as the OD default;
 *   - the chorus has no feedback, only the flanger does: with the Chorus/Delay
 *     feedback parameter at 0 and at 127 the render does not move at all, while
 *     the same parameter of the Flanger/Delay's first stage and of the
 *     Chorus/Flanger's second stage (parameter 9) does;
 *   - a stage's level (parameter 17 for effect 1, 19 for effect 2) gates it
 *     completely: with it at 0 no parameter of that stage can be heard, so
 *     pairs across that stage's parameters agree bit for bit;
 *   - a balance at 0 is all dry and at 127 all wet (glue's balanceDry /
 *     balanceWet), so with the Chorus/Delay's first balance at 0 its rate
 *     cannot matter, and with its second balance at 0 its delay time cannot;
 *   - the phaser stage mixes its wet output back into its input, so with its mix
 *     (parameter 5, or 10 for the second stage) at 0 its rate cannot matter;
 *   - the auto wah's rate and depth modulate its cut-off on their own, so they
 *     are audible at any sensitivity; the sensitivity (parameter 7) decides how
 *     far the envelope opens the filter and the manual (9) where it starts;
 *   - the rotary's speed (parameter 11 of the stage) only selects the slow or
 *     the fast rate column, "64 and above is fast": with both columns equal per
 *     rotor all three speeds agree, and with a horn or drum line level at 0 its
 *     rate column and the separation cannot matter;
 *   - some writes ask for what the program already has and so are
 *     bit-identical to the bare render, which is how the defaults show up:
 *     OD1/OD2 has its first drive at OD with pan 0, level 0x60, its second at
 *     DS with pan 0x7f, level 0x54, the Chorus/Delay's chorus feedback is 0 and
 *     its delay damping is 0x7f, which disables damping, the PH/Rotary's rotary
 *     speed is 0, and the auto wah's filter type and polarity are both 1;
 *   - the stager combinations have no dry path around the effects, so with both
 *     stage levels at 0 the render is the same digital silence as the output
 *     level at 0, while the modulations, which do mix their inputs, are not;
 *   - EFX control source 1 moves effect 1's target parameter and source 2
 *     effect 2's (the drive amount, the balance, the phaser rate, the wah
 *     manual, the rotary speed), so the same parameters and the same CC traffic
 *     without the sources is a different render;
 *   - the control offset is added and clamped, not wrapped: at depth 1 it is
 *     minus the controller value, so from a drive of 0 it cannot move and the
 *     render is bit-identical to the same file with no source at all.
 *
 * The control sources use the unused CCs 21 and 22 rather than 7 or 10, so the
 * "off" member of a pair differs from the "on" member only through the EFX
 * control path.
 *
 *   node make_efx_parallel_repro.mjs [outdir]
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

/** A sustained chord with harmonics enough for a drive, a wah envelope or a
 *  modulated line to be audible, long enough for a line or a rotor to settle. */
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

const CHORUS_DELAY = 0x1100;
const FLANGER_DELAY = 0x1101;
const CHORUS_FLANGER = 0x1102;
const OD12 = 0x1103;
const OD_ROTARY = 0x1104;
const OD_PHASER = 0x1105;
const OD_WAH = 0x1106;
const PH_ROTARY = 0x1107;
const PH_WAH = 0x1108;
const THRU = 0x0000;

// Parameter indices per stage (DT1 a3 = index + 3).  Effect 1 takes 0-4,
// effect 2 takes 5-14, the pans and levels take 15-18, the level 19.
const DRIVE_TYPE = 0;
const DRIVE_AMOUNT = 1;
const AMP_TYPE = 2;
const AMP_SWITCH = 3;
const PH_MANUAL = 0;
const PH_RATE = 1;
const PH_DEPTH = 2;
const PH_RESO = 3;
const PH_MIX = 4;
const MOD_PRE = 0;
const MOD_RATE = 1;
const MOD_DEPTH = 2;
const MOD_FEEDBACK = 3;
const MOD_BALANCE = 4;
const DLY_TIME = 0;
const DLY_FEEDBACK = 1;
const DLY_DAMP = 2;
const DLY_BALANCE = 4;
const WAH_FILTER = 0;
const WAH_SENS = 1;
const WAH_MANUAL = 2;
const WAH_PEAK = 3;
const WAH_RATE = 4;
const WAH_DEPTH = 5;
const WAH_POLARITY = 6;
const ROT_DRUM_SLOW = 0;
const ROT_DRUM_FAST = 1;
const ROT_DRUM_ACCEL = 2;
const ROT_DRUM_LEVEL = 3;
const ROT_HORN_SLOW = 4;
const ROT_HORN_FAST = 5;
const ROT_HORN_ACCEL = 6;
const ROT_HORN_LEVEL = 7;
const ROT_SEP = 8;
const ROT_SPEED = 9;
const PAN1 = 15;
const LEVEL1 = 16;
const PAN2 = 17;
const LEVEL2 = 18;
const LEVEL = 19;

const CC_A = 21; // unused as a channel controller: only the EFX control sees it
const CC_B = 22;

// The first stage's parameters start at 0, the second's at 5.
const p1 = (index) => index;
const p2 = (index) => index + 5;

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

/** Parameters, then source 1 on CC_A and source 2 on CC_B at full depth, then
 *  the ramps; the same file with the ramps and no sources is its pair. */
function withControl(type, setup, pairs) {
    const control = [];
    pairs.forEach(([which, param, value], i) => {
        control.push(efxParam(at + 1 + i * 3, param, value));
        control.push(efxControlSource(at + 2 + i * 3, which, i === 0 ? CC_A : CC_B));
        control.push(efxControlDepth(at + 3 + i * 3, which, 127));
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

const files = {
    // Fallback reference: what a type the engine does not know renders as.
    "gs_efx_p_thru.mid": file(THRU, []),

    // ── OD1 / OD2 (11 03): a drive with an amp simulator on each input ─────
    // Defaults: OD drive 0x30 amp 1 on; OD drive 0x4c amp 3 on; pan 0x60 /
    // level 0x7f, pan 0x54 / level 0x7f, level 0x7f.
    "gs_efx_p_od_base.mid": file(OD12, []),
    // The drive amount of each stage moves both the transfer curve and its
    // input trim.
    "gs_efx_p_od_d1min.mid": file(OD12, [efxParam(at, p1(DRIVE_AMOUNT), 0)]),
    "gs_efx_p_od_d1max.mid": file(OD12, [efxParam(at, p1(DRIVE_AMOUNT), 127)]),
    "gs_efx_p_od_d2min.mid": file(OD12, [efxParam(at, p2(DRIVE_AMOUNT), 0)]),
    "gs_efx_p_od_d2max.mid": file(OD12, [efxParam(at, p2(DRIVE_AMOUNT), 127)]),
    // The type byte picks the preset: 1 is the high-pass distortion.
    "gs_efx_p_od_ds1.mid": file(OD12, [efxParam(at, p1(DRIVE_TYPE), 1)]),
    // The second drive defaults to DS, so 0 selects OD.
    "gs_efx_p_od_ds2.mid": file(OD12, [efxParam(at, p2(DRIVE_TYPE), 0)]),
    // The limit rejects the write rather than clamping it: after DS the 127
    // leaves DS in place, and on its own it leaves the OD default.
    "gs_efx_p_od_ds1_rej.mid": file(OD12, [
        efxParam(at, p1(DRIVE_TYPE), 1), efxParam(at + 1, p1(DRIVE_TYPE), 127)
    ]),
    "gs_efx_p_od_rej.mid": file(OD12, [efxParam(at, p1(DRIVE_TYPE), 127)]),
    // The amp simulator runs while switched off, so only the switch moves the
    // signal; its type is one of four, capped at 3.
    "gs_efx_p_od_amp1off.mid": file(OD12, [efxParam(at, p1(AMP_SWITCH), 0)]),
    "gs_efx_p_od_amp2off.mid": file(OD12, [efxParam(at, p2(AMP_SWITCH), 0)]),
    "gs_efx_p_od_amp1t0.mid": file(OD12, [efxParam(at, p1(AMP_TYPE), 0)]),
    "gs_efx_p_od_amp1t_rej.mid": file(OD12, [efxParam(at, p1(AMP_TYPE), 127)]),
    // The level of a stage (17 for effect 1, 19 for effect 2) gates it: with it
    // at 0 no parameter of that stage can be heard.
    "gs_efx_p_od_l1off_dmin.mid": file(OD12, [
        efxParam(at, LEVEL1, 0), efxParam(at + 1, p1(DRIVE_AMOUNT), 0)
    ]),
    "gs_efx_p_od_l1off_dmax.mid": file(OD12, [
        efxParam(at, LEVEL1, 0), efxParam(at + 1, p1(DRIVE_AMOUNT), 127)
    ]),
    "gs_efx_p_od_l2off_dmin.mid": file(OD12, [
        efxParam(at, LEVEL2, 0), efxParam(at + 1, p2(DRIVE_AMOUNT), 0)
    ]),
    "gs_efx_p_od_l2off_dmax.mid": file(OD12, [
        efxParam(at, LEVEL2, 0), efxParam(at + 1, p2(DRIVE_AMOUNT), 127)
    ]),
    // No dry path around the effects: both stage levels at 0 is the same
    // silence as the output level at 0.
    "gs_efx_p_od_bothoff.mid": file(OD12, [
        efxParam(at, LEVEL1, 0), efxParam(at + 1, LEVEL2, 0)
    ]),
    "gs_efx_p_od_mute.mid": file(OD12, [efxParam(at, LEVEL, 0)]),
    // Each stage has its own pan (parameter 16 for effect 1, 18 for effect 2).
    // The defaults put the first hard left and the second hard right, so
    // swapping the two mirrors the render.
    "gs_efx_p_od_pan1r.mid": file(OD12, [efxParam(at, PAN1, 127)]),
    "gs_efx_p_od_pan2l.mid": file(OD12, [efxParam(at, PAN2, 0)]),
    "gs_efx_p_od_pan_swap.mid": file(OD12, [
        efxParam(at, PAN1, 127), efxParam(at + 1, PAN2, 0)
    ]),
    // Source 1 moves effect 1's drive (its target), source 2 effect 2's.
    "gs_efx_p_od_cc_on.mid": withControl(OD12, [], [
        [1, p1(DRIVE_AMOUNT), 0x20], [2, p2(DRIVE_AMOUNT), 0x20]
    ]),
    "gs_efx_p_od_cc_off.mid": controlOff(OD12, [
        efxParam(at, p1(DRIVE_AMOUNT), 0x20), efxParam(at + 1, p2(DRIVE_AMOUNT), 0x20)
    ]),
    // Only source 2: which stage a source reaches is its own mechanism.
    "gs_efx_p_od_s2_on.mid": withControl(OD12, [], [[2, p2(DRIVE_AMOUNT), 0x20]]),
    "gs_efx_p_od_s2_off.mid": controlOff(OD12, [efxParam(at, p2(DRIVE_AMOUNT), 0x20)]),
    // At depth 1 the offset is minus the controller value, so from a drive of 0
    // it is clamped to 0: identical to no source at all, and to the bare drive
    // of 0.
    "gs_efx_p_od_neg_on.mid": file(OD12, [
        efxParam(at, p1(DRIVE_AMOUNT), 0),
        efxControlSource(at + 1, 1, CC_A), efxControlDepth(at + 2, 1, 1),
        ...ramp(CC_A, TPQ, 0, 127)
    ]),
    "gs_efx_p_od_neg_off.mid": file(OD12, [
        efxParam(at, p1(DRIVE_AMOUNT), 0), ...ramp(CC_A, TPQ, 0, 127)
    ]),

    // ── Chorus / Delay (11 00) ─────────────────────────────────────────────
    // Defaults: chorus pre delay 0x0a rate 0x08 depth 0x78 balance 0x40; delay
    // time 0x6f feedback 0x50 damp 0x7f balance 0x28; pans and levels 0x7f,
    // level 0x60.
    "gs_efx_p_cd_base.mid": file(CHORUS_DELAY, []),
    // The chorus has no feedback: this parameter runs nothing in the first
    // stage, so both extremes are the base render.
    "gs_efx_p_cd_fb0.mid": file(CHORUS_DELAY, [efxParam(at, p1(MOD_FEEDBACK), 0)]),
    "gs_efx_p_cd_fb127.mid": file(CHORUS_DELAY, [efxParam(at, p1(MOD_FEEDBACK), 127)]),
    // The rate (parameter 2) and the depth (3) of the chorus do move it.
    "gs_efx_p_cd_r0.mid": file(CHORUS_DELAY, [efxParam(at, p1(MOD_RATE), 0)]),
    "gs_efx_p_cd_r127.mid": file(CHORUS_DELAY, [efxParam(at, p1(MOD_RATE), 127)]),
    // A balance at 0 is all dry (below 15 the wet gain is 0), so with the first
    // balance at 0 the chorus rate cannot matter.
    "gs_efx_p_cd_bal0.mid": file(CHORUS_DELAY, [efxParam(at, p1(MOD_BALANCE), 0)]),
    "gs_efx_p_cd_bal127.mid": file(CHORUS_DELAY, [efxParam(at, p1(MOD_BALANCE), 127)]),
    "gs_efx_p_cd_dry_r0.mid": file(CHORUS_DELAY, [
        efxParam(at, p1(MOD_BALANCE), 0), efxParam(at + 1, p1(MOD_RATE), 0)
    ]),
    "gs_efx_p_cd_dry_r127.mid": file(CHORUS_DELAY, [
        efxParam(at, p1(MOD_BALANCE), 0), efxParam(at + 1, p1(MOD_RATE), 127)
    ]),
    // The delay's feedback (parameter 7) and HF damp (8) do move the second
    // stage; with its balance (10) at 0 its time (6) cannot.  Damping at 0x7f
    // is the default and turns the damping off, so it renders as the base.
    "gs_efx_p_cd_dfb0.mid": file(CHORUS_DELAY, [efxParam(at, p2(DLY_FEEDBACK), 0)]),
    "gs_efx_p_cd_dfb127.mid": file(CHORUS_DELAY, [efxParam(at, p2(DLY_FEEDBACK), 127)]),
    "gs_efx_p_cd_damp0.mid": file(CHORUS_DELAY, [efxParam(at, p2(DLY_DAMP), 0)]),
    "gs_efx_p_cd_damp127.mid": file(CHORUS_DELAY, [efxParam(at, p2(DLY_DAMP), 127)]),
    "gs_efx_p_cd_dbal0.mid": file(CHORUS_DELAY, [efxParam(at, p2(DLY_BALANCE), 0)]),
    "gs_efx_p_cd_dt0.mid": file(CHORUS_DELAY, [
        efxParam(at, p2(DLY_BALANCE), 0), efxParam(at + 1, p2(DLY_TIME), 0)
    ]),
    "gs_efx_p_cd_dt127.mid": file(CHORUS_DELAY, [
        efxParam(at, p2(DLY_BALANCE), 0), efxParam(at + 1, p2(DLY_TIME), 127)
    ]),
    "gs_efx_p_cd_time0.mid": file(CHORUS_DELAY, [efxParam(at, p2(DLY_TIME), 0)]),
    "gs_efx_p_cd_time127.mid": file(CHORUS_DELAY, [efxParam(at, p2(DLY_TIME), 127)]),
    // Unlike the stager combinations these mix their inputs, so both balances
    // at 0 is still audio, where the level at 0 is not.
    "gs_efx_p_cd_alldry.mid": file(CHORUS_DELAY, [
        efxParam(at, p1(MOD_BALANCE), 0), efxParam(at + 1, p2(DLY_BALANCE), 0)
    ]),
    "gs_efx_p_cd_mute.mid": file(CHORUS_DELAY, [efxParam(at, LEVEL, 0)]),
    // Source 1 moves the chorus balance (5), source 2 the delay's (10); both
    // start below the wet threshold and the ramps carry them over it.
    "gs_efx_p_cd_cc_on.mid": withControl(CHORUS_DELAY, [], [
        [1, p1(MOD_BALANCE), 0x20], [2, p2(DLY_BALANCE), 0x20]
    ]),
    "gs_efx_p_cd_cc_off.mid": controlOff(CHORUS_DELAY, [
        efxParam(at, p1(MOD_BALANCE), 0x20), efxParam(at + 1, p2(DLY_BALANCE), 0x20)
    ]),

    // ── Flanger / Delay (11 01): the first stage's feedback is real ────────
    "gs_efx_p_fl_base.mid": file(FLANGER_DELAY, []),
    "gs_efx_p_fl_fb0.mid": file(FLANGER_DELAY, [efxParam(at, p1(MOD_FEEDBACK), 0)]),
    "gs_efx_p_fl_fb127.mid": file(FLANGER_DELAY, [efxParam(at, p1(MOD_FEEDBACK), 127)]),
    // ── Chorus / Flanger (11 02): and so is the second stage's (parameter 9) ─
    "gs_efx_p_cf_base.mid": file(CHORUS_FLANGER, []),
    "gs_efx_p_cf_sfb0.mid": file(CHORUS_FLANGER, [efxParam(at, p2(MOD_FEEDBACK), 0)]),
    "gs_efx_p_cf_sfb127.mid": file(CHORUS_FLANGER, [efxParam(at, p2(MOD_FEEDBACK), 127)]),
    "gs_efx_p_cf_srate0.mid": file(CHORUS_FLANGER, [efxParam(at, p2(MOD_RATE), 0)]),
    "gs_efx_p_cf_srate127.mid": file(CHORUS_FLANGER, [efxParam(at, p2(MOD_RATE), 127)]),

    // ── PH / Rotary (11 07): the phaser mixed with its input, the rotary ───
    "gs_efx_p_pr_base.mid": file(PH_ROTARY, []),
    "gs_efx_p_pr_r0.mid": file(PH_ROTARY, [efxParam(at, p1(PH_RATE), 0)]),
    "gs_efx_p_pr_r127.mid": file(PH_ROTARY, [efxParam(at, p1(PH_RATE), 127)]),
    "gs_efx_p_pr_res0.mid": file(PH_ROTARY, [efxParam(at, p1(PH_RESO), 0)]),
    "gs_efx_p_pr_res127.mid": file(PH_ROTARY, [efxParam(at, p1(PH_RESO), 127)]),
    // The mix (parameter 5) multiplies the chain's output, so with it at 0 the
    // rate cannot matter.
    "gs_efx_p_pr_wet0_r0.mid": file(PH_ROTARY, [
        efxParam(at, p1(PH_MIX), 0), efxParam(at + 1, p1(PH_RATE), 0)
    ]),
    "gs_efx_p_pr_wet0_r127.mid": file(PH_ROTARY, [
        efxParam(at, p1(PH_MIX), 0), efxParam(at + 1, p1(PH_RATE), 127)
    ]),
    // The speed (parameter 15 here) only selects the rate column: 63 slow, 64
    // fast, against the default of 0.
    "gs_efx_p_pr_spd63.mid": file(PH_ROTARY, [efxParam(at, p2(ROT_SPEED), 63)]),
    "gs_efx_p_pr_spd64.mid": file(PH_ROTARY, [efxParam(at, p2(ROT_SPEED), 64)]),
    // Both columns equal per rotor: the choice cannot matter.
    "gs_efx_p_pr_eqr_slow.mid": file(PH_ROTARY, [
        efxParam(at, p2(ROT_DRUM_SLOW), 0x40), efxParam(at + 1, p2(ROT_DRUM_FAST), 0x40),
        efxParam(at + 2, p2(ROT_HORN_SLOW), 0x10), efxParam(at + 3, p2(ROT_HORN_FAST), 0x10),
        efxParam(at + 4, p2(ROT_SPEED), 0)
    ]),
    "gs_efx_p_pr_eqr_mid.mid": file(PH_ROTARY, [
        efxParam(at, p2(ROT_DRUM_SLOW), 0x40), efxParam(at + 1, p2(ROT_DRUM_FAST), 0x40),
        efxParam(at + 2, p2(ROT_HORN_SLOW), 0x10), efxParam(at + 3, p2(ROT_HORN_FAST), 0x10),
        efxParam(at + 4, p2(ROT_SPEED), 63)
    ]),
    "gs_efx_p_pr_eqr_fast.mid": file(PH_ROTARY, [
        efxParam(at, p2(ROT_DRUM_SLOW), 0x40), efxParam(at + 1, p2(ROT_DRUM_FAST), 0x40),
        efxParam(at + 2, p2(ROT_HORN_SLOW), 0x10), efxParam(at + 3, p2(ROT_HORN_FAST), 0x10),
        efxParam(at + 4, p2(ROT_SPEED), 127)
    ]),
    // A line level at 0 silences its rotor, so its rate column and the
    // separation run nothing.
    "gs_efx_p_pr_hlvl0_sep0.mid": file(PH_ROTARY, [
        efxParam(at, p2(ROT_HORN_LEVEL), 0), efxParam(at + 1, p2(ROT_SEP), 0)
    ]),
    "gs_efx_p_pr_hlvl0_sep127.mid": file(PH_ROTARY, [
        efxParam(at, p2(ROT_HORN_LEVEL), 0), efxParam(at + 1, p2(ROT_SEP), 127)
    ]),
    "gs_efx_p_pr_dslow0.mid": file(PH_ROTARY, [efxParam(at, p2(ROT_DRUM_SLOW), 0)]),
    "gs_efx_p_pr_dslow127.mid": file(PH_ROTARY, [efxParam(at, p2(ROT_DRUM_SLOW), 127)]),
    "gs_efx_p_pr_dlvl0_dslow0.mid": file(PH_ROTARY, [
        efxParam(at, p2(ROT_DRUM_LEVEL), 0), efxParam(at + 1, p2(ROT_DRUM_SLOW), 0)
    ]),
    "gs_efx_p_pr_dlvl0_dslow127.mid": file(PH_ROTARY, [
        efxParam(at, p2(ROT_DRUM_LEVEL), 0), efxParam(at + 1, p2(ROT_DRUM_SLOW), 127)
    ]),
    "gs_efx_p_pr_mute.mid": file(PH_ROTARY, [efxParam(at, LEVEL, 0)]),
    // Source 1 moves the phaser rate (2), source 2 the rotary speed (15) across
    // the slow/fast boundary.
    "gs_efx_p_pr_cc_on.mid": withControl(PH_ROTARY, [], [
        [1, p1(PH_RATE), 0x20], [2, p2(ROT_SPEED), 0x20]
    ]),
    "gs_efx_p_pr_cc_off.mid": controlOff(PH_ROTARY, [
        efxParam(at, p1(PH_RATE), 0x20), efxParam(at + 1, p2(ROT_SPEED), 0x20)
    ]),

    // ── OD / AutoWah (11 06): the drive, then the wah's envelope ───────────
    "gs_efx_p_aw_base.mid": file(OD_WAH, []),
    // The sensitivity (parameter 7) sets how far the envelope opens the filter;
    // the rate (10) and depth (11) modulate it on their own, so they are
    // audible at either end of the sensitivity, and the tone moves with the
    // sensitivity itself.
    "gs_efx_p_aw_sens127.mid": file(OD_WAH, [efxParam(at, p2(WAH_SENS), 127)]),
    "gs_efx_p_aw_s127_r0.mid": file(OD_WAH, [
        efxParam(at, p2(WAH_SENS), 127), efxParam(at + 1, p2(WAH_RATE), 0)
    ]),
    "gs_efx_p_aw_s127_r127.mid": file(OD_WAH, [
        efxParam(at, p2(WAH_SENS), 127), efxParam(at + 1, p2(WAH_RATE), 127)
    ]),
    "gs_efx_p_aw_s0_r0.mid": file(OD_WAH, [
        efxParam(at, p2(WAH_SENS), 0), efxParam(at + 1, p2(WAH_RATE), 0)
    ]),
    "gs_efx_p_aw_s0_r127.mid": file(OD_WAH, [
        efxParam(at, p2(WAH_SENS), 0), efxParam(at + 1, p2(WAH_RATE), 127)
    ]),
    // The manual (9), the peak (11), the filter type (8) and the polarity (14).
    "gs_efx_p_aw_man0.mid": file(OD_WAH, [efxParam(at, p2(WAH_MANUAL), 0)]),
    "gs_efx_p_aw_man127.mid": file(OD_WAH, [efxParam(at, p2(WAH_MANUAL), 127)]),
    "gs_efx_p_aw_peak0.mid": file(OD_WAH, [efxParam(at, p2(WAH_PEAK), 0)]),
    "gs_efx_p_aw_peak127.mid": file(OD_WAH, [efxParam(at, p2(WAH_PEAK), 127)]),
    "gs_efx_p_aw_lpf.mid": file(OD_WAH, [efxParam(at, p2(WAH_FILTER), 0)]),
    "gs_efx_p_aw_bpf.mid": file(OD_WAH, [efxParam(at, p2(WAH_FILTER), 1)]),
    "gs_efx_p_aw_pol0.mid": file(OD_WAH, [efxParam(at, p2(WAH_POLARITY), 0)]),
    "gs_efx_p_aw_pol1.mid": file(OD_WAH, [efxParam(at, p2(WAH_POLARITY), 1)]),
    // The level of a stage gates it in both directions: with the drive's at 0
    // its amount cannot matter, with the wah's at 0 its manual cannot.
    "gs_efx_p_aw_l1off_d0.mid": file(OD_WAH, [
        efxParam(at, LEVEL1, 0), efxParam(at + 1, p1(DRIVE_AMOUNT), 0)
    ]),
    "gs_efx_p_aw_l1off_d127.mid": file(OD_WAH, [
        efxParam(at, LEVEL1, 0), efxParam(at + 1, p1(DRIVE_AMOUNT), 127)
    ]),
    "gs_efx_p_aw_l2off_m0.mid": file(OD_WAH, [
        efxParam(at, LEVEL2, 0), efxParam(at + 1, p2(WAH_MANUAL), 0)
    ]),
    "gs_efx_p_aw_l2off_m127.mid": file(OD_WAH, [
        efxParam(at, LEVEL2, 0), efxParam(at + 1, p2(WAH_MANUAL), 127)
    ]),
    "gs_efx_p_aw_mute.mid": file(OD_WAH, [efxParam(at, LEVEL, 0)]),
    // Source 1 moves the drive amount (2), source 2 the wah manual (9).
    "gs_efx_p_aw_cc_on.mid": withControl(OD_WAH, [], [
        [1, p1(DRIVE_AMOUNT), 0x20], [2, p2(WAH_MANUAL), 0x20]
    ]),
    "gs_efx_p_aw_cc_off.mid": controlOff(OD_WAH, [
        efxParam(at, p1(DRIVE_AMOUNT), 0x20), efxParam(at + 1, p2(WAH_MANUAL), 0x20)
    ]),

    // ── OD / Rotary (11 04) and OD / Phaser (11 05): the second stage's
    //    parameters start at 6, so its offsets must be right there too ──────
    "gs_efx_p_or_base.mid": file(OD_ROTARY, []),
    "gs_efx_p_or_spd64.mid": file(OD_ROTARY, [efxParam(at, p2(ROT_SPEED), 64)]),
    "gs_efx_p_or_hlvl0_sep0.mid": file(OD_ROTARY, [
        efxParam(at, p2(ROT_HORN_LEVEL), 0), efxParam(at + 1, p2(ROT_SEP), 0)
    ]),
    "gs_efx_p_or_hlvl0_sep127.mid": file(OD_ROTARY, [
        efxParam(at, p2(ROT_HORN_LEVEL), 0), efxParam(at + 1, p2(ROT_SEP), 127)
    ]),
    "gs_efx_p_op_base.mid": file(OD_PHASER, []),
    "gs_efx_p_op_r0.mid": file(OD_PHASER, [efxParam(at, p2(PH_RATE), 0)]),
    "gs_efx_p_op_r127.mid": file(OD_PHASER, [efxParam(at, p2(PH_RATE), 127)]),
    "gs_efx_p_op_wet0_r0.mid": file(OD_PHASER, [
        efxParam(at, p2(PH_MIX), 0), efxParam(at + 1, p2(PH_RATE), 0)
    ]),
    "gs_efx_p_op_wet0_r127.mid": file(OD_PHASER, [
        efxParam(at, p2(PH_MIX), 0), efxParam(at + 1, p2(PH_RATE), 127)
    ]),

    // ── PH / AutoWah (11 08): the program, not the legacy SC-88Pair body ───
    "gs_efx_p_pw_base.mid": file(PH_WAH, []),
    "gs_efx_p_pw_sens127.mid": file(PH_WAH, [efxParam(at, p2(WAH_SENS), 127)]),
    "gs_efx_p_pw_r0.mid": file(PH_WAH, [efxParam(at, p1(PH_RATE), 0)]),
    "gs_efx_p_pw_r127.mid": file(PH_WAH, [efxParam(at, p1(PH_RATE), 127)]),
    "gs_efx_p_pw_mute.mid": file(PH_WAH, [efxParam(at, LEVEL, 0)]),
    // The limits here are only on the second stage's filter type and polarity;
    // a 127 on the polarity is rejected and renders as the base, while the
    // manual has no limit and takes 127.
    "gs_efx_p_pw_pol_rej.mid": file(PH_WAH, [efxParam(at, p2(WAH_POLARITY), 127)]),
    "gs_efx_p_pw_filt_rej.mid": file(PH_WAH, [efxParam(at, p2(WAH_FILTER), 127)]),
    "gs_efx_p_pw_man_max.mid": file(PH_WAH, [efxParam(at, p2(WAH_MANUAL), 127)])
};

const outDir = path.resolve(
    process.argv[2] ?? path.join(path.dirname(fileURLToPath(import.meta.url)), "efx_parallel")
);
await fs.mkdir(outDir, { recursive: true });
for (const [name, bytes] of Object.entries(files)) {
    await fs.writeFile(path.join(outDir, name), bytes);
    console.log(`${name} -> ${path.join(outDir, name)}`);
}
