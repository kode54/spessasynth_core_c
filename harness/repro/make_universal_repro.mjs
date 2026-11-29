#!/usr/bin/env node
/**
 * Universal (0x7E / 0x7F) System Exclusive reproducers.
 *
 * The upstream corpus has no universal SysEx at all except the GM system
 * resets, so the device-control, MIDI Tuning Standard bank change and octave
 * tuning branches of the universal handler are unmeasured there.  These files
 * give each branch one short, single-mechanism case: a piano phrase whose
 * tuning or effect state is set by exactly one SysEx message.
 *
 *   node make_universal_repro.mjs [outdir]
 */

import * as fs from "node:fs/promises";
import * as path from "node:path";
import { fileURLToPath } from "node:url";
import { TPQ, buildFile, noteOn, noteOff, program, tempo } from "../tools/midi_writer.mjs";

const CH = 0;
const PROGRAM = 0; // Acoustic Grand

/** A raw universal SysEx: F0 <len> <status> <device> <subID1> <subID2> ... F7 */
function sysex(tick, body) {
    const bytes = [0xf0, ...varLen(body.length), ...body, 0xf7];
    return { tick, data: bytes };
}
function varLen(value) {
    const out = [value & 0x7f];
    value >>= 7;
    while (value > 0) {
        out.unshift((value & 0x7f) | 0x80);
        value >>= 7;
    }
    return out;
}

/** Same phrase on channel 0: one note per semitone step, so per-key tunings
 * are audible and a global tuning is obvious. */
function phrase(startTick = TPQ) {
    const events = [];
    const notes = [60, 61, 62, 63, 64, 65, 66, 67];
    for (const [index, note] of notes.entries()) {
        const at = startTick + index * TPQ;
        events.push(noteOn(at, CH, note, 100));
        events.push(noteOff(at + TPQ - 32, CH, note));
    }
    return events;
}

function file(events) {
    return buildFile([tempo(120), program(0, CH, PROGRAM), ...events]);
}

/* Device control: master volume, fine tuning, coarse tuning. */
const deviceControl = (subID, data) => [0x7f, 0x7f, 0x04, subID, ...data];

/* Global parameter control: 01 01 01 01 <slot> <parameter> <value> */
const globalParam = (slot, parameter, value) =>
    deviceControl(0x05, [0x01, 0x01, 0x01, 0x01, slot, parameter, value]);

/* MTS single note change (realtime): program, count, then key/note/msb/lsb. */
function mtsSingle(tick, changes, bank = false) {
    const body = [0x7f, 0x7f, 0x08, bank ? 0x07 : 0x02];
    if (bank) body.push(0x00); // bank select MSB, ignored by every engine
    body.push(0, changes.length);
    for (const [key, note, cents] of changes) {
        if (note === null) {
            body.push(key, 0x7f, 0x7f, 0x7f); // "no change"
            continue;
        }
        const fraction = Math.round((cents * 16384) / 100);
        body.push(key, note, (fraction >> 7) & 0x7f, fraction & 0x7f);
    }
    return sysex(tick, body);
}

const noChange = [0x7f, 0x7f, 0x7f];

const files = {
    // Master volume at half: 14-bit value 8191.
    "gm2_univ_master_volume.mid": file([
        sysex(TPQ / 2, deviceControl(0x01, [8191 & 0x7f, 8191 >> 7])),
        ...phrase()
    ]),
    // Master fine tuning +50 cents: 14-bit 8192 + 50 * 81.92.
    "gm2_univ_fine_tune.mid": file([
        (() => {
            const value = Math.round(50 * 81.92) + 8192;
            return sysex(TPQ / 2, deviceControl(0x03, [value & 0x7f, value >> 7]));
        })(),
        ...phrase()
    ]),
    // Global parameter control: reverb time 63, chorus rate 96.
    "gm2_univ_global_param.mid": file([
        sysex(TPQ / 2, globalParam(0x01, 0x01, 63)),
        sysex(TPQ / 2 + 1, globalParam(0x02, 0x01, 96)),
        ...phrase()
    ]),
    // Octave tuning, one byte per semitone: every other key +40 cents.
    "gm2_univ_octave_tuning_1b.mid": file([
        sysex(TPQ / 2, [
            0x7f, 0x7f, 0x08, 0x08,
            0, 0, 1, // part mask: channel 0 only
            64, 104, 64, 104, 64, 104, 64, 104, 64, 104, 64, 104
        ]),
        ...phrase()
    ]),
    // Octave tuning, two bytes per semitone: C, E, G at +50 cents.
    "gm2_univ_octave_tuning_2b.mid": file([
        (() => {
            const body = [0x7f, 0x7f, 0x08, 0x09, 0, 0, 1];
            for (let i = 0; i < 12; i++) {
                const cents = i % 4 === 0 ? 50 : 0;
                const value = Math.round(cents * 81.92) + 8192;
                body.push(value & 0x7f, (value >> 7) & 0x7f);
            }
            return sysex(TPQ / 2, body);
        })(),
        ...phrase()
    ]),
    // Negative control: the mask names part 7 (byte 5 bit 0), so the channel 0
    // phrase must stay in tune.
    "gm2_univ_octave_tuning_mask.mid": file([
        (() => {
            const body = [0x7f, 0x7f, 0x08, 0x08, 0, 1, 0];
            for (let i = 0; i < 12; i++) body.push(i % 2 === 0 ? 64 : 104);
            return sysex(TPQ / 2, body);
        })(),
        ...phrase()
    ]),
    // MIDI Tuning Standard single note change (realtime): key 60 -> key 61
    // plus 50 cents, key 64 -> no change.
    "gm2_univ_mts_single.mid": file([
        mtsSingle(TPQ / 2, [
            [60, 61, 50],
            [64, null, 0]
        ]),
        ...phrase()
    ]),
    // The same change through the bank message (sub-status 07), which adds a
    // bank byte before the program.
    "gm2_univ_mts_bank.mid": file([
        mtsSingle(TPQ / 2, [[62, 62, -75]], true),
        ...phrase()
    ]),
    // A bulk dump that retunes every key, then a realtime single note change
    // that puts key 60 back to "no change": the clear must win.
    "gm2_univ_mts_clear.mid": file([
        (() => {
            const body = [0x7e, 0x7f, 0x08, 0x01, 0];
            for (let i = 0; i < 16; i++) body.push(0x20); // 16 byte name
            for (let n = 0; n < 128; n++) {
                if (n >= 60 && n < 72) {
                    // 100 cents is 16384, one past the 14-bit maximum
                    const fraction = 16383;
                    body.push(n, (fraction >> 7) & 0x7f, fraction & 0x7f);
                } else {
                    body.push(...noChange);
                }
            }
            return sysex(TPQ / 4, body);
        })(),
        mtsSingle(TPQ / 2, [[60, null, 0]]),
        ...phrase()
    ])
};

const outDir = path.resolve(
    process.argv[2] ?? path.join(path.dirname(fileURLToPath(import.meta.url)), "univ")
);
await fs.mkdir(outDir, { recursive: true });
for (const [name, bytes] of Object.entries(files)) {
    await fs.writeFile(path.join(outDir, name), bytes);
    console.log(`${name} -> ${path.join(outDir, name)}`);
}
