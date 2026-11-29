#!/usr/bin/env node
/**
 * GS drive-family (Overdrive 01 10, Distortion 01 11) reproducers.
 *
 * Upstream's JS engine registers only the seven legacy insertion effects, so
 * both engines fall back to thru for these types on the corpus, and the SNR
 * gate says nothing about them.  Each file here moves exactly one mechanism of
 * the ported chain (L+R -> drive -> amp simulator -> shelves -> pan), so the
 * C renders group by md5 exactly where the mechanisms are wired: a parameter
 * that changes nothing, or a rejected out-of-limit value that changes
 * something, points straight at the broken link.
 *
 *   node make_efx_drive_repro.mjs [outdir]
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

/** Held chord: enough sustain for the DC blocker, amp echo, and shelves to
 * settle, and rich enough harmonics for the clipper to bite. */
function phrase(startTick = TPQ) {
    const events = [];
    for (const [index, note] of [40, 47, 52, 55, 64].entries()) {
        const at = startTick + index * (TPQ / 4);
        events.push(noteOn(at, CH, note, 110));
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

const OVERDRIVE = 0x0110;
const DISTORTION = 0x0111;
const THRU = 0x0000;

// EFX parameter numbers are DT1 a3 0x03..0x16 (parameter 1..20).
const P_DRIVE = 0x03; // 1: drive, limit 3
const P_AMP_TYPE = 0x04; // 2: amp simulator model, limit 1
const P_AMP_SWITCH = 0x05; // 3: amp simulator on/off
const P_LOW_GAIN = 0x13; // 17: low shelf gain
const P_HIGH_GAIN = 0x14; // 18: high shelf gain
const P_PAN = 0x15; // 19: pan
const P_LEVEL = 0x16; // 20: output level

function file(events) {
    return buildFile([tempo(120), gsModeOn(0), program(TPQ / 4, CH, 25), ...events]);
}

/** Assign, select the type, then the parameter traffic and the phrase. */
function efxCase(type, setup) {
    return [efxAssign(TPQ / 2), efxType(TPQ / 2 + 1, type), ...setup, ...phrase()];
}

const at = TPQ / 2 + 2;

const files = {
    // Fallback reference: the same phrase with the thru effect.  The JS engine
    // renders every file below as this; it also pins what the un-distorted
    // baseline looks like for the C side.
    "gs_efx_dv_thru.mid": file(efxCase(THRU, [])),

    // Defaults of each type (drive 0x30 / amp Built-In on / level 0x60, and
    // drive 0x4c / amp Small on / level 0x54).
    "gs_efx_dv_od_base.mid": file(efxCase(OVERDRIVE, [])),
    "gs_efx_dv_ds_base.mid": file(efxCase(DISTORTION, [])),

    // Drive parameter sweeps: gain = preset gain * max(value, 1), post gain
    // steps through the 7-entry table, so 0, 3, and the 0x30 default are three
    // distinct clipping regimes.
    "gs_efx_dv_od_drive0.mid": file(efxCase(OVERDRIVE, [efxParam(at, P_DRIVE, 0)])),
    "gs_efx_dv_od_drive3.mid": file(efxCase(OVERDRIVE, [efxParam(at, P_DRIVE, 3)])),

    // Negative controls: the limit table caps the parameter at 3 (the 0x30
    // default only exists because reset() writes the array directly), so 100
    // and 127 must both render bit-identical to od_base.
    "gs_efx_dv_od_drive100.mid": file(efxCase(OVERDRIVE, [efxParam(at, P_DRIVE, 100)])),
    "gs_efx_dv_od_drive_reject.mid": file(efxCase(OVERDRIVE, [efxParam(at, P_DRIVE, 127)])),

    // Amp switch off: the chain stops at the clipper (the amp keeps running
    // internally, its output is just not selected).
    "gs_efx_dv_od_ampoff.mid": file(efxCase(OVERDRIVE, [efxParam(at, P_AMP_SWITCH, 0)])),
    // Amp model 0 (Small: shelf, cabinet, .565 gain) instead of the default 1.
    "gs_efx_dv_od_amp_small.mid": file(efxCase(OVERDRIVE, [efxParam(at, P_AMP_TYPE, 0)])),
    // Negative control: model 2 is rejected (limit 1), so this equals od_base.
    "gs_efx_dv_od_amp_reject.mid": file(efxCase(OVERDRIVE, [efxParam(at, P_AMP_TYPE, 2)])),

    // Two-band EQ: kill the low shelf, kill the high shelf.
    "gs_efx_dv_od_lowcut.mid": file(efxCase(OVERDRIVE, [efxParam(at, P_LOW_GAIN, 0)])),
    "gs_efx_dv_od_highcut.mid": file(efxCase(OVERDRIVE, [efxParam(at, P_HIGH_GAIN, 0)])),

    // Pan hard left, and output level 0 (levelGain floor: near silence).
    "gs_efx_dv_od_pan_left.mid": file(efxCase(OVERDRIVE, [efxParam(at, P_PAN, 0)])),
    "gs_efx_dv_od_mute.mid": file(efxCase(OVERDRIVE, [efxParam(at, P_LEVEL, 0)])),

    // EFX control source 1 modulates the drive: CC 2 at full depth sweeps the
    // clip harder as the phrase runs.
    "gs_efx_dv_od_cc_drive_on.mid": file(
        efxCase(OVERDRIVE, [
            efxControlSource(at, 1, 2),
            efxControlDepth(at + 1, 1, 127),
            ...ramp(2, TPQ, 0, 127)
        ])
    ),
    // Same CC 2 ramp with no control source: the channel-side CC handling is
    // identical in both files, so any difference between the two renders is
    // the EFX control path alone.
    "gs_efx_dv_od_cc_drive_off.mid": file(
        efxCase(OVERDRIVE, [...ramp(2, TPQ, 0, 127)])
    ),
    // EFX control source 2 modulates the pan, paired with the same ramp with
    // the source off.
    "gs_efx_dv_od_cc_pan_on.mid": file(
        efxCase(OVERDRIVE, [
            efxControlSource(at, 2, 4),
            efxControlDepth(at + 1, 2, 127),
            ...ramp(4, TPQ, 0, 127)
        ])
    ),
    "gs_efx_dv_od_cc_pan_off.mid": file(
        efxCase(OVERDRIVE, [...ramp(4, TPQ, 0, 127)])
    )
};

const outDir = path.resolve(
    process.argv[2] ?? path.join(path.dirname(fileURLToPath(import.meta.url)), "efx_drive")
);
await fs.mkdir(outDir, { recursive: true });
for (const [name, bytes] of Object.entries(files)) {
    await fs.writeFile(path.join(outDir, name), bytes);
    console.log(`${name} -> ${path.join(outDir, name)}`);
}
