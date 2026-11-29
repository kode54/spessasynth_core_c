/**
 * Strips a sound bank down to only what a MIDI file actually plays, using
 * spessasynth_core's own editing facilities.
 *
 * The reproducer needs one preset out of Tyroland's several hundred, and one
 * key out of that preset's range. `BasicMIDI.getUsedProgramsAndKeys` walks the
 * file the same way the sequencer would — tracking bank selects, drum
 * channels, ports and key shift — and reports preset -> note -> velocities.
 * `BasicSoundBank.trim` then drops every preset that map does not mention,
 * every preset zone outside the used key/velocity combinations, and the
 * instrument zones under them; it finishes by calling `removeUnusedElements`,
 * which unlinks the now-orphaned instruments and samples.
 *
 * The result is a bank that renders the input MIDI identically and nothing
 * else, which is what makes it safe to attach to a bug report.
 *
 *   tsx strip_bank.ts <in.sf2> <in.mid> <out.sf2>
 */

import * as fs from "node:fs/promises";
import * as path from "node:path";
import {
    BasicMIDI,
    SoundBankLoader,
    SpessaLog
} from "../../../spessasynth_core/src";

const args = process.argv.slice(2);
if (args.length !== 3) {
    console.error("usage: tsx strip_bank.ts <in.sf2> <in.mid> <out.sf2>");
    process.exit(2);
}
const [bankPath, midiPath, outPath] = args.map((a) => path.resolve(a));

/* trim() narrates every zone it drops at info level, which is worth seeing when
 * the result looks wrong and is pure noise otherwise. */
SpessaLog.setLogLevel(Boolean(process.env.SPESSA_VERBOSE), true, true);

/**
 * node's readFile returns a Buffer that may be a view into a shared pool for
 * small reads, so the underlying ArrayBuffer is only safe to hand over whole
 * when the view covers all of it.
 */
async function readArrayBuffer(p: string): Promise<ArrayBuffer> {
    const buf = await fs.readFile(p);
    if (buf.byteOffset === 0 && buf.byteLength === buf.buffer.byteLength) {
        return buf.buffer as ArrayBuffer;
    }
    return buf.buffer.slice(
        buf.byteOffset,
        buf.byteOffset + buf.byteLength
    ) as ArrayBuffer;
}

const bank = SoundBankLoader.fromArrayBuffer(await readArrayBuffer(bankPath));
const mid = BasicMIDI.fromArrayBuffer(await readArrayBuffer(midiPath));

const before = {
    presets: bank.presets.length,
    instruments: bank.instruments.length,
    samples: bank.samples.length
};

const used = mid.getUsedProgramsAndKeys(bank);
console.log(`\n${path.basename(midiPath)} uses:`);
for (const [preset, keys] of used) {
    const notes = [...keys.keys()].sort((a, b) => a - b);
    const velocities = new Set<number>();
    for (const set of keys.values()) {
        for (const v of set) {
            velocities.add(v);
        }
    }
    console.log(
        `  ${preset.bankMSB}:${preset.program} "${preset.name}"` +
            ` — notes [${notes.join(", ")}]` +
            ` velocities [${[...velocities].sort((a, b) => a - b).join(", ")}]`
    );
}

bank.trim(used);

/* No extended limits: a one-preset bank has no need for the xdta chunk, and
 * leaving it out keeps the file readable by anything that takes an SF2. */
const out = bank.writeSF2({
    writeExtendedLimits: false,
    software: "spessasynth_core_c repro"
});
const bytes = out instanceof Uint8Array ? out : new Uint8Array(out);
await fs.writeFile(outPath, bytes);

const inSize = (await fs.stat(bankPath)).size;
console.log(
    `\n  presets    ${before.presets} -> ${bank.presets.length}` +
        `\n  instruments ${before.instruments} -> ${bank.instruments.length}` +
        `\n  samples     ${before.samples} -> ${bank.samples.length}` +
        `\n  bytes       ${inSize.toLocaleString()} -> ${bytes.byteLength.toLocaleString()}` +
        ` (${((bytes.byteLength / inSize) * 100).toFixed(4)}%)` +
        `\n\nwrote ${outPath}`
);
