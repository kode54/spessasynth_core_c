#!/usr/bin/env node
/**
 * GS series-combination reproducers: OD/DS -> Chorus, Flanger, Delay
 * (02 00-02 05), EH -> Chorus, Flanger, Delay (02 06-02 08) and Chorus ->
 * Delay, Flanger -> Delay, Chorus -> Flanger (02 09-02 0B).
 *
 * As with the earlier GS EFX batches, these types are absent from the JS
 * engine's legacy insertion list (thru, stereo EQ, phaser, auto pan, auto wah,
 * Ph AutoWah, tremolo), so the SNR gate cannot speak for them: the JS side
 * renders every file here as thru.  Engagement is proven on the C side alone —
 * render each file with build/ss_render_c and check that the md5s group exactly
 * where the mechanisms predict:
 *
 *   - the amp type and switch (params 3, 4 of the drive combinations) are
 *     limited to 3 and 1, so writing 127 or 2 is refused and the render stays
 *     on the default (bit-identical to base);
 *   - the feedback column saturates at +-98 %, so 0 and 15 agree, and 113 and
 *     127 agree, while 64 is the empty loop;
 *   - the modulation depth is exponential from zero, so at depth 0 the LFO
 *     swings nothing and the rate is irrelevant (rate 0 and 127 agree);
 *   - the HF damp is Bypass from 120 up, so 120, 127 and the 0x7f default agree;
 *   - a balance of 0 gates the stage out entirely, which leaves only the front
 *     end, so the three stages of a group agree bit for bit (OD -> Chorus,
 *     Flanger and Delay at level 0x50; the DS trio at 0x48);
 *   - the enhancer's sensitivity is clamped at 1, so 0 and 1 agree, and its mix
 *     of 0 leaves the DC blocker alone, so all three EH types agree at balance
 *     0; with the mix at its default and balance 0 the sensitivity moves only
 *     the enhanced left side — the right side of the Chorus and Flanger types is
 *     not enhanced and follows only through the mono send into the system
 *     effects — while EH -> Delay, the type that does enhance both sides, moves
 *     both;
 *   - both balances at 0 make the modulation series a bare passthrough, so all
 *     three types agree; the first balance at 0 and the second at 127 leaves the
 *     second stage alone, so Chorus -> Delay and Flanger -> Delay — whose second
 *     stage parameters are the same delay — agree bit for bit while Chorus ->
 *     Flanger, whose second stage is a flanger, does not;
 *   - the SC-88Pro moves the flanger's feedback with EFX control source 1
 *     instead of its balance: with the feedback parameter at 0 and a depth of 1
 *     (a negative offset) the clamped feedback cannot move and the balance is
 *     not controlled, so Flanger -> Delay is bit-identical with the source set
 *     or not, while Chorus -> Delay — whose balance the source does move — is not;
 *   - a level of 0 is silence for every type.
 *
 * The control sources use the unused CCs 21 and 22 rather than 7 or 10, so the
 * "off" member of a pair differs from the "on" member only through the EFX
 * control path.
 *
 *   node make_efx_combo_repro.mjs [outdir]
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

/** A sustained pad: the delay and modulation stages need a steady input and
 *  seconds enough for the loop to build up. */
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

const OD_CHORUS = 0x0200;
const OD_FLANGER = 0x0201;
const OD_DELAY = 0x0202;
const DS_CHORUS = 0x0203;
const DS_FLANGER = 0x0204;
const DS_DELAY = 0x0205;
const EH_CHORUS = 0x0206;
const EH_FLANGER = 0x0207;
const EH_DELAY = 0x0208;
const CHO_DELAY = 0x0209;
const FLA_DELAY = 0x020a;
const CHO_FLANGER = 0x020b;
const THRU = 0x0000;

// The drive front end (02 00-02 05): 1 drive, 2 drive pan, 3 amp type, 4 amp
// switch.
const DRIVE = 0x03;
const DRIVE_PAN = 0x04;
const AMP_TYPE = 0x05;
const AMP_SWITCH = 0x06;

// The enhancer front end (02 06-02 08): 1 sensitivity, 2 mix level.
const SENS = 0x03;
const MIX = 0x04;

// The second stage of the six drive and enhancer combinations: 6 pre delay (a
// delay stage: delay time), 7 rate (delay: feedback), 8 depth (delay: HF damp),
// 9 feedback, 10 balance.
const S_PRE = 0x08;
const S_RATE = 0x09;
const S_DEPTH = 0x0a;
const S_FEEDBACK = 0x0b;
const S_BAL = 0x0c;

// The modulation series (02 09-02 0B): 1-5 the first stage, 6-10 the second.
const F_PRE = 0x03;
const F_RATE = 0x04;
const F_DEPTH = 0x05;
const F_FEEDBACK = 0x06;
const F_BAL = 0x07;

// The shared tail: 17 low gain, 18 high gain, 20 level.
const LOW = 0x13;
const HIGH = 0x14;
const LEVEL = 0x16;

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

/** Source 1 moves one front-end parameter, source 2 the balance. */
function controlPair(type, parameter, setup = []) {
    return file(efxCase(type, [
        efxParam(at, parameter, 0x20),
        ...setup,
        efxControlSource(at + 1, 1, CC_A), efxControlDepth(at + 2, 1, 127),
        efxControlSource(at + 3, 2, CC_B), efxControlDepth(at + 4, 2, 127),
        ...ramp(CC_A, TPQ, 0, 127), ...ramp(CC_B, TPQ, 0, 127)
    ]));
}

/** The same file with the same parameter and the same CC traffic, but with no
 *  control sources at all. */
function controlOff(type, parameter, setup = []) {
    return file(efxCase(type, [
        efxParam(at, parameter, 0x20),
        ...setup,
        ...ramp(CC_A, TPQ, 0, 127), ...ramp(CC_B, TPQ, 0, 127)
    ]));
}

/** Source 1 at the shallowest depth: (1 - 64) x value / 63 is -value, so the
 *  parameter goes down as the controller goes up. */
function negativeControl(parameter, value) {
    return [
        efxParam(at, parameter, value),
        efxControlSource(at + 1, 1, CC_A), efxControlDepth(at + 2, 1, 1),
        ...ramp(CC_A, TPQ, 0, 127)
    ];
}

const files = {
    // Fallback reference: the JS engine renders every file below as this.
    "gs_efx_cb_thru.mid": file(efxCase(THRU, [])),

    // ── OD -> Chorus (02 00) ───────────────────────────────────────────────
    // Defaults: drive 0x30, drive pan 0x40, amp type 1, amp off, chorus pre
    // delay 0x0a, rate 0x08, depth 0x48, balance 0x40, EQ 0x40/0x40, level
    // 0x50.
    "gs_efx_cb_odcho_base.mid": file(efxCase(OD_CHORUS, [])),
    // The drive level, from the linear part of the program's curve to its full
    // overdrive.
    "gs_efx_cb_odcho_drv0.mid": file(efxCase(OD_CHORUS, [efxParam(at, DRIVE, 0)])),
    "gs_efx_cb_odcho_drv127.mid": file(efxCase(OD_CHORUS, [efxParam(at, DRIVE, 127)])),
    // The amp simulator: switched on, and two of its four types.
    "gs_efx_cb_odcho_amp_on.mid": file(efxCase(OD_CHORUS, [efxParam(at, AMP_SWITCH, 1)])),
    "gs_efx_cb_odcho_amp0.mid": file(efxCase(OD_CHORUS, [
        efxParam(at, AMP_SWITCH, 1), efxParam(at, AMP_TYPE, 0)
    ])),
    "gs_efx_cb_odcho_amp2.mid": file(efxCase(OD_CHORUS, [
        efxParam(at, AMP_SWITCH, 1), efxParam(at, AMP_TYPE, 2)
    ])),
    // The two limits: the amp type stops at 3 and the switch at 1, so both
    // writes are refused and the render stays on the defaults (bit-identical
    // to base).
    "gs_efx_cb_odcho_amp127.mid": file(efxCase(OD_CHORUS, [efxParam(at, AMP_TYPE, 127)])),
    "gs_efx_cb_odcho_ampsw2.mid": file(efxCase(OD_CHORUS, [efxParam(at, AMP_SWITCH, 2)])),
    // The drive pan: the panned drive is the dry signal and its mono sum feeds
    // the chorus line, so the two extremes mirror the dry side and leave the
    // wet half.
    "gs_efx_cb_odcho_pan0.mid": file(efxCase(OD_CHORUS, [efxParam(at, DRIVE_PAN, 0)])),
    "gs_efx_cb_odcho_pan127.mid": file(efxCase(OD_CHORUS, [efxParam(at, DRIVE_PAN, 127)])),
    // The chorus stage's rate, and the same pair at depth 0, where the LFO
    // swings nothing and the rate cannot matter (bit-identical).
    "gs_efx_cb_odcho_rate0.mid": file(efxCase(OD_CHORUS, [efxParam(at, S_RATE, 0)])),
    "gs_efx_cb_odcho_rate127.mid": file(efxCase(OD_CHORUS, [efxParam(at, S_RATE, 127)])),
    "gs_efx_cb_odcho_d0_rate0.mid": file(efxCase(OD_CHORUS, [
        efxParam(at, S_DEPTH, 0), efxParam(at, S_RATE, 0)
    ])),
    "gs_efx_cb_odcho_d0_rate127.mid": file(efxCase(OD_CHORUS, [
        efxParam(at, S_DEPTH, 0), efxParam(at, S_RATE, 127)
    ])),
    // Balance 0: the chorus is out, so only the drive front end is left and the
    // three OD types agree; 127: the chorus alone.
    "gs_efx_cb_odcho_dry.mid": file(efxCase(OD_CHORUS, [efxParam(at, S_BAL, 0)])),
    "gs_efx_cb_odcho_wet.mid": file(efxCase(OD_CHORUS, [efxParam(at, S_BAL, 127)])),
    // Level 0: silence.
    "gs_efx_cb_odcho_mute.mid": file(efxCase(OD_CHORUS, [efxParam(at, LEVEL, 0)])),
    // EFX control source 1 -> drive pan (param 2), source 2 -> balance.
    "gs_efx_cb_odcho_cc_on.mid": controlPair(OD_CHORUS, DRIVE_PAN),
    "gs_efx_cb_odcho_cc_off.mid": controlOff(OD_CHORUS, DRIVE_PAN),

    // ── OD -> Flanger (02 01) ──────────────────────────────────────────────
    "gs_efx_cb_odfla_base.mid": file(efxCase(OD_FLANGER, [])),
    // The flanger's feedback (param 9): the column saturates at +-98 %, so 0
    // and 15 are the same loop gain, as are 113 and 127; 64 is the empty loop.
    "gs_efx_cb_odfla_fb0.mid": file(efxCase(OD_FLANGER, [efxParam(at, S_FEEDBACK, 0)])),
    "gs_efx_cb_odfla_fb15.mid": file(efxCase(OD_FLANGER, [efxParam(at, S_FEEDBACK, 15)])),
    "gs_efx_cb_odfla_fb64.mid": file(efxCase(OD_FLANGER, [efxParam(at, S_FEEDBACK, 64)])),
    "gs_efx_cb_odfla_fb113.mid": file(efxCase(OD_FLANGER, [efxParam(at, S_FEEDBACK, 113)])),
    "gs_efx_cb_odfla_fb127.mid": file(efxCase(OD_FLANGER, [efxParam(at, S_FEEDBACK, 127)])),
    "gs_efx_cb_odfla_dry.mid": file(efxCase(OD_FLANGER, [efxParam(at, S_BAL, 0)])),
    "gs_efx_cb_odfla_mute.mid": file(efxCase(OD_FLANGER, [efxParam(at, LEVEL, 0)])),

    // ── OD -> Delay (02 02) ────────────────────────────────────────────────
    "gs_efx_cb_oddel_base.mid": file(efxCase(OD_DELAY, [])),
    // The delay stage: 6 delay time (the Dly3 column, one 32 kHz sample at the
    // top of it), 7 feedback, 8 HF damp.
    "gs_efx_cb_oddel_time0.mid": file(efxCase(OD_DELAY, [efxParam(at, S_PRE, 0)])),
    "gs_efx_cb_oddel_time127.mid": file(efxCase(OD_DELAY, [efxParam(at, S_PRE, 127)])),
    "gs_efx_cb_oddel_fb64.mid": file(efxCase(OD_DELAY, [efxParam(at, S_RATE, 64)])),
    "gs_efx_cb_oddel_fb127.mid": file(efxCase(OD_DELAY, [efxParam(at, S_RATE, 127)])),
    // The HF damp is Bypass from 120 up, so 120 agrees with the 0x7f default;
    // 0 is the column's own corner.
    "gs_efx_cb_oddel_hf120.mid": file(efxCase(OD_DELAY, [efxParam(at, S_DEPTH, 120)])),
    "gs_efx_cb_oddel_hf0.mid": file(efxCase(OD_DELAY, [efxParam(at, S_DEPTH, 0)])),
    "gs_efx_cb_oddel_dry.mid": file(efxCase(OD_DELAY, [efxParam(at, S_BAL, 0)])),
    "gs_efx_cb_oddel_mute.mid": file(efxCase(OD_DELAY, [efxParam(at, LEVEL, 0)])),

    // ── DS -> Chorus, Flanger, Delay (02 03-02 05) ─────────────────────────
    "gs_efx_cb_dscho_base.mid": file(efxCase(DS_CHORUS, [])),
    "gs_efx_cb_dsfla_base.mid": file(efxCase(DS_FLANGER, [])),
    "gs_efx_cb_dsdel_base.mid": file(efxCase(DS_DELAY, [])),
    // The distortion side of the same three stages: the same front end at the
    // same level (0x48), so balance 0 puts all three in one group of their own
    // (the OD trio is at level 0x50 and stays separate).
    "gs_efx_cb_dscho_dry.mid": file(efxCase(DS_CHORUS, [efxParam(at, S_BAL, 0)])),
    "gs_efx_cb_dsfla_dry.mid": file(efxCase(DS_FLANGER, [efxParam(at, S_BAL, 0)])),
    "gs_efx_cb_dsdel_dry.mid": file(efxCase(DS_DELAY, [efxParam(at, S_BAL, 0)])),
    "gs_efx_cb_dscho_mute.mid": file(efxCase(DS_CHORUS, [efxParam(at, LEVEL, 0)])),

    // ── EH -> Chorus (02 06) ───────────────────────────────────────────────
    // Defaults: sensitivity 0x40, mix level 0x7f, chorus pre delay 0x40, rate
    // 0x08, depth 0x65, balance 0x40, level 0x50.
    "gs_efx_cb_ehcho_base.mid": file(efxCase(EH_CHORUS, [])),
    // The sensitivity is clamped at 1, so 0 and 1 agree; 127 is eight times the
    // 0 dB point.
    "gs_efx_cb_ehcho_s0.mid": file(efxCase(EH_CHORUS, [efxParam(at, SENS, 0)])),
    "gs_efx_cb_ehcho_s1.mid": file(efxCase(EH_CHORUS, [efxParam(at, SENS, 1)])),
    "gs_efx_cb_ehcho_s127.mid": file(efxCase(EH_CHORUS, [efxParam(at, SENS, 127)])),
    // A mix level of 0 with balance 0 leaves the bare DC blocker on both sides,
    // which all three EH types share at level 0x50.
    "gs_efx_cb_ehcho_flat.mid": file(efxCase(EH_CHORUS, [
        efxParam(at, MIX, 0), efxParam(at, S_BAL, 0)
    ])),
    "gs_efx_cb_ehfla_flat.mid": file(efxCase(EH_FLANGER, [
        efxParam(at, MIX, 0), efxParam(at, S_BAL, 0), efxParam(at, LEVEL, 0x50)
    ])),
    "gs_efx_cb_ehdel_flat.mid": file(efxCase(EH_DELAY, [
        efxParam(at, MIX, 0), efxParam(at, S_BAL, 0), efxParam(at, LEVEL, 0x50)
    ])),
    // Balance 0 with the mix at its default: only the enhancer's dry output is
    // left, so the sensitivity moves the left channel (rms 0.01720 -> 0.01680).
    // This type does not enhance the right side, so its right channel follows
    // only through the mono send into the system effects (0.01741 -> 0.01739);
    // EH -> Delay, which does enhance it, moves both (0.01740 -> 0.01694).
    "gs_efx_cb_ehcho_dry_s0.mid": file(efxCase(EH_CHORUS, [
        efxParam(at, SENS, 0), efxParam(at, S_BAL, 0)
    ])),
    "gs_efx_cb_ehcho_dry_s64.mid": file(efxCase(EH_CHORUS, [
        efxParam(at, SENS, 0x40), efxParam(at, S_BAL, 0)
    ])),
    "gs_efx_cb_ehcho_dry_s127.mid": file(efxCase(EH_CHORUS, [
        efxParam(at, SENS, 127), efxParam(at, S_BAL, 0)
    ])),
    "gs_efx_cb_ehdel_dry_s0.mid": file(efxCase(EH_DELAY, [
        efxParam(at, SENS, 0), efxParam(at, S_BAL, 0), efxParam(at, LEVEL, 0x50)
    ])),
    "gs_efx_cb_ehdel_dry_s64.mid": file(efxCase(EH_DELAY, [
        efxParam(at, SENS, 0x40), efxParam(at, S_BAL, 0), efxParam(at, LEVEL, 0x50)
    ])),
    "gs_efx_cb_ehdel_dry_s127.mid": file(efxCase(EH_DELAY, [
        efxParam(at, SENS, 127), efxParam(at, S_BAL, 0), efxParam(at, LEVEL, 0x50)
    ])),
    // EFX control source 1 -> sensitivity (param 1), source 2 -> balance.
    "gs_efx_cb_ehcho_cc_on.mid": controlPair(EH_CHORUS, SENS),
    "gs_efx_cb_ehcho_cc_off.mid": controlOff(EH_CHORUS, SENS),

    // ── EH -> Flanger, Delay (02 07, 02 08) ────────────────────────────────
    "gs_efx_cb_ehfla_base.mid": file(efxCase(EH_FLANGER, [])),
    "gs_efx_cb_ehdel_base.mid": file(efxCase(EH_DELAY, [])),
    // The flanger's feedback (param 9) again: the same saturating column.
    "gs_efx_cb_ehfla_fb64.mid": file(efxCase(EH_FLANGER, [efxParam(at, S_FEEDBACK, 64)])),
    "gs_efx_cb_ehfla_fb127.mid": file(efxCase(EH_FLANGER, [efxParam(at, S_FEEDBACK, 127)])),
    "gs_efx_cb_ehcho_mute.mid": file(efxCase(EH_CHORUS, [efxParam(at, LEVEL, 0)])),
    "gs_efx_cb_ehfla_mute.mid": file(efxCase(EH_FLANGER, [efxParam(at, LEVEL, 0)])),
    "gs_efx_cb_ehdel_mute.mid": file(efxCase(EH_DELAY, [efxParam(at, LEVEL, 0)])),

    // ── Chorus -> Delay (02 09) ────────────────────────────────────────────
    // Defaults: chorus pre delay 0x0a, rate 0x09, depth 0x78, feedback 0,
    // balance 0x40; delay 0x6f, feedback 0x50, HF damp 0x7f, feedback 0,
    // balance 0x30; EQ 0x40/0x40, level 0x7f.
    "gs_efx_cb_chdel_base.mid": file(efxCase(CHO_DELAY, [])),
    // The first stage's depth at 0: the LFO swings nothing, so its rate cannot
    // matter (bit-identical pair).
    "gs_efx_cb_chdel_d0_rate0.mid": file(efxCase(CHO_DELAY, [
        efxParam(at, F_DEPTH, 0), efxParam(at, F_RATE, 0)
    ])),
    "gs_efx_cb_chdel_d0_rate127.mid": file(efxCase(CHO_DELAY, [
        efxParam(at, F_DEPTH, 0), efxParam(at, F_RATE, 127)
    ])),
    // Both balances at 0: the signal runs through both stages' dry taps only,
    // so the three types agree at level 0x7f (Chorus -> Flanger needs its level
    // raised from the 0x70 default).
    "gs_efx_cb_chdel_pas.mid": file(efxCase(CHO_DELAY, [
        efxParam(at, F_BAL, 0), efxParam(at, S_BAL, 0)
    ])),
    "gs_efx_cb_fladel_pas.mid": file(efxCase(FLA_DELAY, [
        efxParam(at, F_BAL, 0), efxParam(at, S_BAL, 0)
    ])),
    "gs_efx_cb_chfla_pas.mid": file(efxCase(CHO_FLANGER, [
        efxParam(at, F_BAL, 0), efxParam(at, S_BAL, 0), efxParam(at, LEVEL, 0x7f)
    ])),
    // First balance 0, second balance 127: the second stage alone, which is the
    // same delay in Chorus -> Delay and Flanger -> Delay (their parameters 6-10
    // agree by default), and a flanger in Chorus -> Flanger.
    "gs_efx_cb_chdel_wet2.mid": file(efxCase(CHO_DELAY, [
        efxParam(at, F_BAL, 0), efxParam(at, S_BAL, 127)
    ])),
    "gs_efx_cb_fladel_wet2.mid": file(efxCase(FLA_DELAY, [
        efxParam(at, F_BAL, 0), efxParam(at, S_BAL, 127)
    ])),
    "gs_efx_cb_chfla_wet2.mid": file(efxCase(CHO_FLANGER, [
        efxParam(at, F_BAL, 0), efxParam(at, S_BAL, 127), efxParam(at, LEVEL, 0x7f)
    ])),
    // The first stage alone, with the same four parameters on both types: the
    // chorus and the flanger curves (and the flanger's 180-degree pair) are all
    // that differs.
    "gs_efx_cb_chdel_wet1.mid": file(efxCase(CHO_DELAY, [
        efxParam(at, F_PRE, 0x0a), efxParam(at, F_RATE, 0x09), efxParam(at, F_DEPTH, 0x78),
        efxParam(at, F_BAL, 127), efxParam(at, S_BAL, 0), efxParam(at, LEVEL, 0x7f)
    ])),
    "gs_efx_cb_fladel_wet1.mid": file(efxCase(FLA_DELAY, [
        efxParam(at, F_PRE, 0x0a), efxParam(at, F_RATE, 0x09), efxParam(at, F_DEPTH, 0x78),
        efxParam(at, F_BAL, 127), efxParam(at, S_BAL, 0), efxParam(at, LEVEL, 0x7f)
    ])),
    // Level 0: silence.
    "gs_efx_cb_chdel_mute.mid": file(efxCase(CHO_DELAY, [efxParam(at, LEVEL, 0)])),
    "gs_efx_cb_fladel_mute.mid": file(efxCase(FLA_DELAY, [efxParam(at, LEVEL, 0)])),
    "gs_efx_cb_chfla_mute.mid": file(efxCase(CHO_FLANGER, [efxParam(at, LEVEL, 0)])),
    // EFX control source 1 -> the first balance (the chorus' feedback it also
    // moves is not used by a chorus), source 2 -> the second balance.
    "gs_efx_cb_chdel_cc_on.mid": controlPair(CHO_DELAY, F_BAL),
    "gs_efx_cb_chdel_cc_off.mid": controlOff(CHO_DELAY, F_BAL),

    // ── Flanger -> Delay (02 0A) ───────────────────────────────────────────
    "gs_efx_cb_fladel_base.mid": file(efxCase(FLA_DELAY, [])),
    // The flanger's feedback (param 4): the same saturating column as above.
    "gs_efx_cb_fladel_fb0.mid": file(efxCase(FLA_DELAY, [efxParam(at, F_FEEDBACK, 0)])),
    "gs_efx_cb_fladel_fb64.mid": file(efxCase(FLA_DELAY, [efxParam(at, F_FEEDBACK, 64)])),
    "gs_efx_cb_fladel_fb113.mid": file(efxCase(FLA_DELAY, [efxParam(at, F_FEEDBACK, 113)])),
    "gs_efx_cb_fladel_fb127.mid": file(efxCase(FLA_DELAY, [efxParam(at, F_FEEDBACK, 127)])),
    // The SC-88Pro's control source 1 moves the flanger's feedback, not its
    // balance: with the feedback at 0 and a depth of 1 the offset is negative,
    // so the clamped feedback cannot move and the balance is untouched, leaving
    // the render bit-identical to the one with no control source at all.  The
    // chorus pair below is the same construction and does move, because its
    // balance is the parameter the source drives.
    "gs_efx_cb_fladel_nc_on.mid": file(efxCase(FLA_DELAY, negativeControl(F_FEEDBACK, 0))),
    "gs_efx_cb_fladel_nc_off.mid": file(efxCase(FLA_DELAY, [
        efxParam(at, F_FEEDBACK, 0), ...ramp(CC_A, TPQ, 0, 127)
    ])),
    "gs_efx_cb_chdel_nc_on.mid": file(efxCase(CHO_DELAY, negativeControl(F_FEEDBACK, 0))),
    "gs_efx_cb_chdel_nc_off.mid": file(efxCase(CHO_DELAY, [
        efxParam(at, F_FEEDBACK, 0), ...ramp(CC_A, TPQ, 0, 127)
    ])),

    // ── Chorus -> Flanger (02 0B) ──────────────────────────────────────────
    // Defaults: chorus pre delay 0x0a, rate 0x08, depth 0x78, balance 0x40;
    // flanger pre delay 0x10, rate 0x0b, depth 0x18, feedback 0x68, balance
    // 0x40; EQ 0x40/0x40, level 0x70.
    "gs_efx_cb_chfla_base.mid": file(efxCase(CHO_FLANGER, [])),
    // The flanger's feedback is param 9 here (the second stage).
    "gs_efx_cb_chfla_fb0.mid": file(efxCase(CHO_FLANGER, [efxParam(at, S_FEEDBACK, 0)])),
    "gs_efx_cb_chfla_fb127.mid": file(efxCase(CHO_FLANGER, [efxParam(at, S_FEEDBACK, 127)])),
    // The second stage's depth at 0: its rate cannot matter.
    "gs_efx_cb_chfla_d0_rate0.mid": file(efxCase(CHO_FLANGER, [
        efxParam(at, S_DEPTH, 0), efxParam(at, S_RATE, 0)
    ])),
    "gs_efx_cb_chfla_d0_rate127.mid": file(efxCase(CHO_FLANGER, [
        efxParam(at, S_DEPTH, 0), efxParam(at, S_RATE, 127)
    ])),
    // EFX control source 1 -> the first balance, source 2 -> the second.
    "gs_efx_cb_chfla_cc_on.mid": controlPair(CHO_FLANGER, F_BAL),
    "gs_efx_cb_chfla_cc_off.mid": controlOff(CHO_FLANGER, F_BAL)
};

const outDir = path.resolve(
    process.argv[2] ?? path.join(path.dirname(fileURLToPath(import.meta.url)), "efx_combo")
);
await fs.mkdir(outDir, { recursive: true });
for (const [name, bytes] of Object.entries(files)) {
    await fs.writeFile(path.join(outDir, name), bytes);
    console.log(`${name} -> ${path.join(outDir, name)}`);
}
