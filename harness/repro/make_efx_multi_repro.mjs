#!/usr/bin/env node
/**
 * GS multi reproducer: Rotary Multi (03 00), Guitar Multi 1/2/3 (04 00-02),
 * Clean Guitar Multi 1/2 (04 03-04), Bass Multi (04 05), Rhodes Multi
 * (04 06), Keyboard Multi (05 00).
 *
 * Each file moves one parameter, or removes one of the gains around one
 * block, so a difference between two renders — or between the two engines —
 * points at one mechanism.  The predictions below are what the md5 groups
 * must show; they hold on the C side alone, and the same files run through
 * both engines measure the same mechanisms against upstream.
 *
 * Rotary Multi (rm): plain GSEffect — no output lag, both paths of the
 * drive switch run every sample.
 *   - the drive switch (only 0-1) and the mid Q (only 0-4) reject bad
 *     writes: a 127 on the switch and a 5 on the Q stay at the defaults,
 *     and writing 0 then 127 to the switch leaves the 0 standing;
 *   - switch 0 feeds the rotor the drive block's DC-blocked input instead
 *     of the driven signal, and under it the drive column is inaudible;
 *   - the speed switch (parameter 17, at 64 or above) swaps which rate the
 *     rotors ramp to: 64 and 127 are one render, and parameter 13 (the
 *     fast rate) is inaudible while the effect is slow;
 *   - control source 1 sweeps the drive, control source 2 flips the speed
 *     switch when the ramp crosses 64 mid-phrase;
 *   - level 0 is digital silence and nothing under it is audible.
 *
 * Guitar 1 (g1, compressor front), Guitar 3 (g3, wah front) — the delay
 * multis; Guitar 2 (g2) — the EQ multi without a delay:
 *   - the switches reject 127 (a refused 127 after a written 0 leaves the
 *     0), the amp type rejects 4, and the mid Q (g2) rejects 5;
 *   - the compressor switch swaps the compressed signal for the dry one
 *     (the dynamics still run);
 *   - the drive switch bypasses the amp too, and the amp switch only the
 *     amp (both amps run, so neither switch clicks);
 *   - the chorus switch only selects the flanger curve and feedback: g1
 *     starts in chorus mode, g2's chorus wet is 0, so g2's chorus switch
 *     is inaudible;
 *   - g3's wah runs when switched off, and its filter type takes 0-1;
 *   - control sources: g1 drive / delay level, g2 drive / chorus level,
 *     g3 wah manual / drive; level 0 mutes.
 *
 * Clean 1 (c1), Clean 2 (c2): compressor plus EQ plus chorus plus delay,
 * c2 with a DC blocker and a manual/depth/rate wah in place of the
 * compressor; the mid Q rejects 5, the switches reject 127, c2's wah
 * filter type rejects 2.  Control sources: c1 chorus level / delay level,
 * c2 wah manual / delay level.
 *
 * Bass Multi (bm): the g2 chain with the bass drive presets and the bass
 * amp simulator: the amp type takes 0-2 (3 is refused), the amp starts
 * switched off (its switch turns it on), the distortion switch selects
 * the second drive preset, and control sources are drive / chorus level.
 *
 * Rhodes Multi (rh): dual enhancers, phaser, swing chorus, tone, tremolo:
 * the chorus switch (flanger), tremolo pan, tremolo wave (0-4) and tremolo
 * switch reject bad writes; the tone filter at 120-127 is the off full-
 * gain pass, so 120 sounds like the default 127 while 100 engages the low
 * pass; the tremolo LFO runs when switched off; control sources sweep the
 * tremolo rate and depth.
 *
 * Keyboard Multi (km): ring modulator, per-channel EQ (the right band is
 * a boosted preset band until any different mid-band write clears it),
 * pitch shifter, phaser, delay: the mid Q rejects 5, the mode rejects 5,
 * the coarse pitch is refused at 77 and at 39 (40-76 allowed); writing a
 * mid-band parameter its stored value keeps the boosted preset band, while
 * writing a different mid frequency clears it; control sources sweep the
 * ring frequency and the ring dry/wet balance.
 *
 *   node make_efx_multi_repro.mjs [outdir]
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

/** A wide spread chord: the drive, wah, ring and pitch blocks all need
 *  harmonics and a sustained tone to hear what they do. */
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

const THRU = 0x0000;
const RM = 0x0300;
const G1 = 0x0400;
const G2 = 0x0401;
const G3 = 0x0402;
const C1 = 0x0403;
const C2 = 0x0404;
const BM = 0x0405;
const RH = 0x0406;
const KM = 0x0500;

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

/** Control source `which` (on its own CC) at depth 127 over a single
 *  parameter, the CC ramped 0-127 through the phrase. */
function ctl(type, which, param, setup = []) {
    const ccUsed = which === 1 ? CC_A : CC_B;
    return file(type, [
        ...setup,
        efxControlSource(at, which, ccUsed),
        efxControlDepth(at + 1, which, 127),
        ...ramp(ccUsed, TPQ, 0, 127)
    ]);
}

/** The same CC ramps with no source assigned: the base render. */
function ctlOff(type) {
    return file(type, [...ramp(CC_A, TPQ, 0, 127), ...ramp(CC_B, TPQ, 0, 127)]);
}

/** A parameter, then a 127 the limit must refuse: the pair shows the
 *  refused write leaves the first value standing. */
function thenReject(type, index, value) {
    return file(type, [efxParam(at, index, value), efxParam(at + 1, index, 127)]);
}

const files = {
    // Fallback reference: what a type the engine does not know renders as.
    "gs_efx_mt_thru.mid": file(THRU, []),

    // ── Rotary Multi (03 00) ───────────────────────────────────────────────
    // Defaults: drive 13, drive switch 1, mid Q 0, slow mode, level 96.
    "gs_efx_mt_rm_base.mid": file(RM, []),
    "gs_efx_mt_rm_d13.mid": file(RM, [efxParam(at, 0, 13)]),
    "gs_efx_mt_rm_sw1.mid": file(RM, [efxParam(at, 1, 1)]),
    // The switch's limit of 1 and the mid Q's limit of 4 refuse bad writes.
    "gs_efx_mt_rm_sw_rej.mid": file(RM, [efxParam(at, 1, 127)]),
    "gs_efx_mt_rm_q_rej.mid": file(RM, [efxParam(at, 4, 5)]),
    // Switch 0: the rotor hears the drive's dry input; the drive column is
    // inaudible under it, and a refused 127 leaves the written 0 standing.
    "gs_efx_mt_rm_sw0.mid": file(RM, [efxParam(at, 1, 0)]),
    "gs_efx_mt_rm_sw0_d127.mid": file(RM, [efxParam(at, 1, 0), efxParam(at + 1, 0, 127)]),
    "gs_efx_mt_rm_sw0_then_rej.mid": thenReject(RM, 1, 0),
    // The speed switch (parameter 17, on at 64): 64 and 127 are one render;
    // parameter 13 (a fast-mode rate) is inaudible while slow, and moves the
    // rotor once fast.
    "gs_efx_mt_rm_fast.mid": file(RM, [efxParam(at, 16, 64)]),
    "gs_efx_mt_rm_fast127.mid": file(RM, [efxParam(at, 16, 127)]),
    "gs_efx_mt_rm_fastp12.mid": file(RM, [efxParam(at, 16, 64), efxParam(at + 1, 12, 64)]),
    "gs_efx_mt_rm_p12_127.mid": file(RM, [efxParam(at, 12, 127)]),
    // Source 1 sweeps the drive; source 2 flips the speed switch mid-phrase.
    "gs_efx_mt_rm_ctl1.mid": ctl(RM, 1, 0),
    "gs_efx_mt_rm_ctl2.mid": ctl(RM, 2, 16),
    "gs_efx_mt_rm_ctloff.mid": ctlOff(RM),
    // Level 0: silence, nothing under it audible.
    "gs_efx_mt_rm_lev0.mid": file(RM, [efxParam(at, 19, 0)]),
    "gs_efx_mt_rm_lev0_sw0.mid": file(RM, [efxParam(at, 19, 0), efxParam(at + 1, 1, 0)]),

    // ── Guitar Multi 1 (04 00) ─────────────────────────────────────────────
    "gs_efx_mt_g1_base.mid": file(G1, []),
    "gs_efx_mt_g1_sw1.mid": file(G1, [efxParam(at, 3, 1)]),
    "gs_efx_mt_g1_ch0.mid": file(G1, [efxParam(at, 11, 0)]),
    "gs_efx_mt_g1_sw_rej.mid": file(G1, [efxParam(at, 3, 127)]),
    // The compressor switch really swaps the compressed signal for the dry.
    "gs_efx_mt_g1_compsw0.mid": file(G1, [efxParam(at, 3, 0)]),
    "gs_efx_mt_g1_sw_then_rej.mid": thenReject(G1, 3, 0),
    // The amp switch, the flanger curve, the delay level at 0.
    "gs_efx_mt_g1_amp0.mid": file(G1, [efxParam(at, 7, 0)]),
    "gs_efx_mt_g1_chorus1.mid": file(G1, [efxParam(at, 11, 1)]),
    "gs_efx_mt_g1_delay0.mid": file(G1, [efxParam(at, 18, 0)]),
    // Source 1 sweeps the drive (on by default), source 2 the delay level.
    "gs_efx_mt_g1_ctl1.mid": ctl(G1, 1, 5),
    "gs_efx_mt_g1_ctl2.mid": ctl(G1, 2, 18),
    "gs_efx_mt_g1_ctloff.mid": ctlOff(G1),
    "gs_efx_mt_g1_lev0.mid": file(G1, [efxParam(at, 19, 0)]),
    "gs_efx_mt_g1_lev0_ch1.mid": file(G1, [efxParam(at, 19, 0), efxParam(at + 1, 11, 1)]),

    // ── Guitar Multi 2 (04 01) ─────────────────────────────────────────────
    "gs_efx_mt_g2_base.mid": file(G2, []),
    // The distortion switch selects the second drive preset (it starts off).
    "gs_efx_mt_g2_drv1.mid": file(G2, [efxParam(at, 4, 1)]),
    "gs_efx_mt_g2_q2.mid": file(G2, [efxParam(at, 11, 2)]),
    // The chorus switch is inaudible: the chorus wet (parameter 19) is 0.
    "gs_efx_mt_g2_ch0.mid": file(G2, [efxParam(at, 14, 0)]),
    // The mid Q's limit of 4 and the amp type's limit of 3 refuse writes.
    "gs_efx_mt_g2_q_rej.mid": file(G2, [efxParam(at, 11, 5)]),
    "gs_efx_mt_g2_amp_rej.mid": file(G2, [efxParam(at, 6, 4)]),
    // A written Q of 0 with a refused 127 on top keeps the 0.
    "gs_efx_mt_g2_q0.mid": file(G2, [efxParam(at, 11, 0)]),
    "gs_efx_mt_g2_q_then_rej.mid": thenReject(G2, 11, 0),
    // The drive switch bypasses the amp too; the amp runs either way.
    "gs_efx_mt_g2_drvon0.mid": file(G2, [efxParam(at, 8, 0)]),
    "gs_efx_mt_g2_ctl1.mid": ctl(G2, 1, 5),
    "gs_efx_mt_g2_ctl2.mid": ctl(G2, 2, 18),
    "gs_efx_mt_g2_ctloff.mid": ctlOff(G2),
    "gs_efx_mt_g2_lev0.mid": file(G2, [efxParam(at, 19, 0)]),
    "gs_efx_mt_g2_lev0_shelf0.mid": file(G2, [efxParam(at, 19, 0), efxParam(at + 1, 9, 0)]),

    // ── Guitar Multi 3 (04 02) ─────────────────────────────────────────────
    "gs_efx_mt_g3_base.mid": file(G3, []),
    "gs_efx_mt_g3_won1.mid": file(G3, [efxParam(at, 3, 1)]),
    "gs_efx_mt_g3_dsw1.mid": file(G3, [efxParam(at, 4, 1)]),
    // The wah filter type takes only 0-1.
    "gs_efx_mt_g3_wt_rej.mid": file(G3, [efxParam(at, 0, 2)]),
    // The wah runs when switched off; only its output path switches.
    "gs_efx_mt_g3_woff.mid": file(G3, [efxParam(at, 3, 0)]),
    "gs_efx_mt_g3_wtype0.mid": file(G3, [efxParam(at, 0, 0)]),
    "gs_efx_mt_g3_dsw0.mid": file(G3, [efxParam(at, 4, 0)]),
    "gs_efx_mt_g3_delay0.mid": file(G3, [efxParam(at, 18, 0)]),
    // Source 1 sweeps the wah manual, source 2 the drive (on by default).
    "gs_efx_mt_g3_ctl1.mid": ctl(G3, 1, 1),
    "gs_efx_mt_g3_ctl2.mid": ctl(G3, 2, 5),
    "gs_efx_mt_g3_ctloff.mid": ctlOff(G3),
    "gs_efx_mt_g3_lev0.mid": file(G3, [efxParam(at, 19, 0)]),
    "gs_efx_mt_g3_lev0_woff.mid": file(G3, [efxParam(at, 19, 0), efxParam(at + 1, 3, 0)]),

    // ── Clean Guitar Multi 1 (04 03) ───────────────────────────────────────
    "gs_efx_mt_c1_base.mid": file(C1, []),
    "gs_efx_mt_c1_csw1.mid": file(C1, [efxParam(at, 3, 1)]),
    "gs_efx_mt_c1_ch0.mid": file(C1, [efxParam(at, 9, 0)]),
    "gs_efx_mt_c1_csw_rej.mid": file(C1, [efxParam(at, 3, 127)]),
    "gs_efx_mt_c1_csw0.mid": file(C1, [efxParam(at, 3, 0)]),
    "gs_efx_mt_c1_csw_then_rej.mid": thenReject(C1, 3, 0),
    // The chorus switch picks the flanger curve (and its feedback).
    "gs_efx_mt_c1_chorus1.mid": file(C1, [efxParam(at, 9, 1)]),
    // The delay's HF damp (parameter 17): 127 default vs no damp.
    "gs_efx_mt_c1_damp0.mid": file(C1, [efxParam(at, 16, 0)]),
    "gs_efx_mt_c1_ctl1.mid": ctl(C1, 1, 13),
    "gs_efx_mt_c1_ctl2.mid": ctl(C1, 2, 17),
    "gs_efx_mt_c1_ctloff.mid": ctlOff(C1),
    "gs_efx_mt_c1_lev0.mid": file(C1, [efxParam(at, 19, 0)]),
    "gs_efx_mt_c1_lev0_ch1.mid": file(C1, [efxParam(at, 19, 0), efxParam(at + 1, 9, 1)]),

    // ── Clean Guitar Multi 2 (04 04) ───────────────────────────────────────
    "gs_efx_mt_c2_base.mid": file(C2, []),
    "gs_efx_mt_c2_won1.mid": file(C2, [efxParam(at, 5, 1)]),
    "gs_efx_mt_c2_ch0.mid": file(C2, [efxParam(at, 11, 0)]),
    "gs_efx_mt_c2_wt_rej.mid": file(C2, [efxParam(at, 0, 2)]),
    "gs_efx_mt_c2_wsw_rej.mid": file(C2, [efxParam(at, 5, 127)]),
    "gs_efx_mt_c2_woff.mid": file(C2, [efxParam(at, 5, 0)]),
    // The wah's cycle rate (depth and manual stay at their defaults).
    "gs_efx_mt_c2_wrate0.mid": file(C2, [efxParam(at, 3, 0)]),
    "gs_efx_mt_c2_chorus1.mid": file(C2, [efxParam(at, 11, 1)]),
    "gs_efx_mt_c2_ctl1.mid": ctl(C2, 1, 1),
    "gs_efx_mt_c2_ctl2.mid": ctl(C2, 2, 18),
    "gs_efx_mt_c2_ctloff.mid": ctlOff(C2),
    "gs_efx_mt_c2_lev0.mid": file(C2, [efxParam(at, 19, 0)]),
    "gs_efx_mt_c2_lev0_woff.mid": file(C2, [efxParam(at, 19, 0), efxParam(at + 1, 5, 0)]),

    // ── Bass Multi (04 05) ─────────────────────────────────────────────────
    "gs_efx_mt_bm_base.mid": file(BM, []),
    "gs_efx_mt_bm_csw1.mid": file(BM, [efxParam(at, 3, 1)]),
    "gs_efx_mt_bm_q1.mid": file(BM, [efxParam(at, 11, 1)]),
    "gs_efx_mt_bm_csw_rej.mid": file(BM, [efxParam(at, 3, 127)]),
    // The bass amp type takes 0-2: 3 is refused.
    "gs_efx_mt_bm_amp_rej.mid": file(BM, [efxParam(at, 6, 3)]),
    // The amp starts off: its switch turns it on.
    "gs_efx_mt_bm_amp1.mid": file(BM, [efxParam(at, 7, 1)]),
    // The amp type is inaudible while the amp is switched off (it runs, but
    // its output is bypassed), so this stays on the defaults.
    "gs_efx_mt_bm_amptype1.mid": file(BM, [efxParam(at, 6, 1)]),
    "gs_efx_mt_bm_dsw1.mid": file(BM, [efxParam(at, 4, 1)]),
    "gs_efx_mt_bm_chorus1.mid": file(BM, [efxParam(at, 14, 1)]),
    "gs_efx_mt_bm_ctl1.mid": ctl(BM, 1, 5),
    "gs_efx_mt_bm_ctl2.mid": ctl(BM, 2, 18),
    "gs_efx_mt_bm_ctloff.mid": ctlOff(BM),
    "gs_efx_mt_bm_lev0.mid": file(BM, [efxParam(at, 19, 0)]),
    "gs_efx_mt_bm_lev0_amp0.mid": file(BM, [efxParam(at, 19, 0), efxParam(at + 1, 7, 1)]),

    // ── Rhodes Multi (04 06) ───────────────────────────────────────────────
    "gs_efx_mt_rh_base.mid": file(RH, []),
    "gs_efx_mt_rh_ch0.mid": file(RH, [efxParam(at, 7, 0)]),
    "gs_efx_mt_rh_trem1.mid": file(RH, [efxParam(at, 18, 1)]),
    // 120-127 is the tone filter's off state: 120 sounds like the 127.
    "gs_efx_mt_rh_tone120.mid": file(RH, [efxParam(at, 8, 120)]),
    "gs_efx_mt_rh_chsw_rej.mid": file(RH, [efxParam(at, 7, 127)]),
    "gs_efx_mt_rh_wave_rej.mid": file(RH, [efxParam(at, 15, 5)]),
    "gs_efx_mt_rh_trem_rej.mid": file(RH, [efxParam(at, 18, 127)]),
    "gs_efx_mt_rh_flanger.mid": file(RH, [efxParam(at, 7, 1)]),
    "gs_efx_mt_rh_trem0.mid": file(RH, [efxParam(at, 18, 0)]),
    // The tone low pass engages below 120.
    "gs_efx_mt_rh_tone100.mid": file(RH, [efxParam(at, 8, 100)]),
    "gs_efx_mt_rh_ctl1.mid": ctl(RH, 1, 16),
    "gs_efx_mt_rh_ctl2.mid": ctl(RH, 2, 17),
    "gs_efx_mt_rh_ctloff.mid": ctlOff(RH),
    "gs_efx_mt_rh_lev0.mid": file(RH, [efxParam(at, 19, 0)]),
    "gs_efx_mt_rh_lev0_trem0.mid": file(RH, [efxParam(at, 19, 0), efxParam(at + 1, 18, 0)]),

    // ── Keyboard Multi (05 00) ─────────────────────────────────────────────
    "gs_efx_mt_km_base.mid": file(KM, []),
    "gs_efx_mt_km_q2.mid": file(KM, [efxParam(at, 4, 2)]),
    "gs_efx_mt_km_midg69.mid": file(KM, [efxParam(at, 5, 69)]),
    "gs_efx_mt_km_mode0.mid": file(KM, [efxParam(at, 9, 0)]),
    // The mid Q rejects 5, the mode rejects 5, the coarse pitch rejects 77
    // and 39 (only 40-76 land).
    "gs_efx_mt_km_q_rej.mid": file(KM, [efxParam(at, 4, 5)]),
    "gs_efx_mt_km_mode_rej.mid": file(KM, [efxParam(at, 9, 5)]),
    "gs_efx_mt_km_coarse_hi.mid": file(KM, [efxParam(at, 7, 77)]),
    "gs_efx_mt_km_coarse_lo.mid": file(KM, [efxParam(at, 7, 39)]),
    // A different mid frequency clears the boosted preset band (right
    // channel only); writing a mid gain's stored value keeps it (km_midg69).
    "gs_efx_mt_km_presetfreq.mid": file(KM, [efxParam(at, 3, 64)]),
    "gs_efx_mt_km_mode1.mid": file(KM, [efxParam(at, 9, 1)]),
    "gs_efx_mt_km_pitchdry.mid": file(KM, [efxParam(at, 10, 0)]),
    "gs_efx_mt_km_ringdry.mid": file(KM, [efxParam(at, 1, 0)]),
    "gs_efx_mt_km_delay0.mid": file(KM, [efxParam(at, 18, 0)]),
    "gs_efx_mt_km_phmix0.mid": file(KM, [efxParam(at, 15, 0)]),
    "gs_efx_mt_km_ctl1.mid": ctl(KM, 1, 0),
    "gs_efx_mt_km_ctl2.mid": ctl(KM, 2, 1),
    "gs_efx_mt_km_ctloff.mid": ctlOff(KM),
    "gs_efx_mt_km_lev0.mid": file(KM, [efxParam(at, 19, 0)]),
    "gs_efx_mt_km_lev0_mode1.mid": file(KM, [efxParam(at, 19, 0), efxParam(at + 1, 9, 1)])
};

const outDir = path.resolve(
    process.argv[2] ?? path.join(path.dirname(fileURLToPath(import.meta.url)), "efx_multi")
);
await fs.mkdir(outDir, { recursive: true });
for (const [name, bytes] of Object.entries(files)) {
    await fs.writeFile(path.join(outDir, name), bytes);
    console.log(`${name} -> ${path.join(outDir, name)}`);
}
