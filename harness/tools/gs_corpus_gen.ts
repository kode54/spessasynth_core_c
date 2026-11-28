/**
 * Synthesizes a GS system-equalizer corpus: the a2 0x02 parameter group, the
 * per-part equalizer switch (tone map a3 0x20) and the EFX-to-EQ routing
 * switch (EFX a3 0x1f). Nothing in upstream's corpus sends a2 0x02 or tone-map
 * 0x20, so these files are the only coverage of the two-band shelf DSP and of
 * which parts reach it. Run with tsx from harness/:
 *   ../../spessasynth_core/node_modules/.bin/tsx tools/gs_corpus_gen.ts [outDir]
 * Default outDir is the upstream corpus dir so run.mjs grades them.
 */
import * as fs from "node:fs";
import * as path from "node:path";
import { MIDITestMaker } from "../../../spessasynth_core/tests/midi_file/midi_test_maker";

const OUT = process.argv[2]
    ?? "/home/chris/Source/Repos/spessasynth_core/tests/midi_file/output/midi";
fs.mkdirSync(OUT, { recursive: true });

async function emit(test: MIDITestMaker, name: string) {
    test.wait(960).cc(1, 1);
    test.flush();
    const file = name.replaceAll(" ", "_").toLowerCase() + ".mid";
    fs.writeFileSync(path.join(OUT, file), new Uint8Array(test.writeMIDI()));
    console.log("wrote " + file);
}

// A pattern that spans the equalizer's two corners (225/425 Hz and 3000/6000
// Hz), so both shelf stages are excited by every test.
function pattern(test: MIDITestMaker) {
    test.note(36, 120).wait(240);
    test.note(48, 115).wait(240);
    test.note(60, 110).wait(240);
    test.note(72, 120).wait(240);
    test.note(84, 100).wait(240);
    test.note(96, 90).wait(960);
}

// The four writes of the equalizer group: a3 0 = low frequency selector,
// 1 = low gain, 2 = high frequency selector, 3 = high gain. 64 is unity gain;
// both engines clamp the deviation to +/-12 dB.
function eq(test: MIDITestMaker, lowFreq: number, lowGain: number,
           highFreq: number, highGain: number) {
    test.gs(0x40, 0x02, 0x00, [lowFreq]);
    test.gs(0x40, 0x02, 0x01, [lowGain]);
    test.gs(0x40, 0x02, 0x02, [highFreq]);
    test.gs(0x40, 0x02, 0x03, [highGain]);
}

// One band at each extreme, the other band left at its flat default: this is
// what makes the SNR difference attributable to a single stage.
const GAINS: [string, number, number, number, number][] = [
    ["Low Boost", 0, 127, 0, 64],
    ["Low Cut", 0, 0, 0, 64],
    ["High Boost", 0, 64, 0, 127],
    ["High Cut", 0, 64, 0, 0],
    ["Low 425 Boost", 1, 120, 0, 64],
    ["High 6000 Boost", 0, 64, 1, 120],
    ["Both Bands Up", 1, 112, 1, 104],
    ["Both Bands Down", 0, 8, 1, 16]
];
for (const [name, lowFreq, lowGain, highFreq, highGain] of GAINS) {
    const t = new MIDITestMaker(`GS EQ ${name}`, { system: "gs" });
    t.init(0, 0, 0, { reverbDepth: 0, chorusDepth: 0, variationDepth: 0 });
    eq(t, lowFreq, lowGain, highFreq, highGain);
    t.wait(480);
    pattern(t);
    await emit(t, `GS EQ ${name}`);
}

// Every a3 case stepped in one file: each state gets a short motif, so the
// handler's four branches each move the render against the reference.
{
    const t = new MIDITestMaker("GS EQ Param Sweep", { system: "gs" });
    t.init(0, 0, 0, { reverbDepth: 0, chorusDepth: 0, variationDepth: 0 });
    for (const gain of [0, 24, 64, 100, 127]) {
        const selector = gain & 1;
        eq(t, selector, gain, selector, 127 - gain);
        t.wait(120);
        t.note(36, 120).wait(240);
        t.note(60, 115).wait(240);
        t.note(96, 100).wait(480);
    }
    await emit(t, "GS EQ Param Sweep");
}

// Per-part switch.  GS part 1 is channel 0 and part 2 is channel 1, so part 1
// is switched out of the equalizer while part 2 stays in it: the same boosted
// EQ has to leave one part dry and lift the other.
{
    const t = new MIDITestMaker("GS EQ Part Routing", { system: "gs" });
    eq(t, 0, 127, 1, 127);
    t.gs(0x40, 0x41, 0x20, [0]); // part 1 (channel 0) equalizer off
    t.gs(0x40, 0x42, 0x20, [1]); // part 2 (channel 1) equalizer on
    t.init(0, 0, 0, { reverbDepth: 0, chorusDepth: 0, variationDepth: 0 });
    t.wait(480);
    pattern(t);
    t.switchChannel(1);
    t.init(0, 0, 16, { reverbDepth: 0, chorusDepth: 0, variationDepth: 0 });
    pattern(t);
    await emit(t, "GS EQ Part Routing");
}

// The switch off for every part with a boosted EQ: nothing reaches the
// equalizer, so the render must match the flat one apart from the writes.
// Two melodic parts rather than a drum part, so the row measures the routing
// switch and not the scva-v7 drum-tail divergence the corpus already carries.
{
    const t = new MIDITestMaker("GS EQ All Parts Off", { system: "gs" });
    eq(t, 0, 127, 1, 127);
    for (let part = 0; part <= 15; part++)
        t.gs(0x40, 0x40 | part, 0x20, [0]);
    t.init(0, 0, 0, { reverbDepth: 0, chorusDepth: 0, variationDepth: 0 });
    t.switchChannel(1);
    t.init(0, 0, 16, { reverbDepth: 0, chorusDepth: 0, variationDepth: 0 });
    t.switchChannel(0);
    t.wait(480);
    pattern(t);
    t.switchChannel(1);
    pattern(t);
    await emit(t, "GS EQ All Parts Off");
}

// EFX to equalizer routing.  A phaser is bound to the EFX block, part 1 is
// assigned to it (tone map 0x22), and sendEQSwitch (EFX a3 0x1f) decides
// whether the effect output is equalized on its way to the stereo bus.
for (const send of [1, 0]) {
    const t = new MIDITestMaker(`GS EQ EFX Send ${send ? "On" : "Off"}`,
        { system: "gs" });
    t.gs(0x40, 0x03, 0x00, [0x01, 0x20]); // EFX type 0x0120 = PHASER
    t.gs(0x40, 0x03, 0x03, [90]); // EFX parameter 3 (rate)
    t.gs(0x40, 0x03, 0x1f, [send]); // send EQ switch
    eq(t, 0, 127, 1, 127);
    t.gs(0x40, 0x41, 0x22, [1]); // part 1 (channel 0) EFX assign
    t.init(0, 0, 0, { reverbDepth: 40, chorusDepth: 0, variationDepth: 0 });
    t.wait(480);
    pattern(t);
    await emit(t, `GS EQ EFX Send ${send ? "On" : "Off"}`);
}

// A GS reset drops the equalizer parameters (they are not locked), so the
// second half of the file plays flat again.
{
    const t = new MIDITestMaker("GS EQ Reset Drops EQ", { system: "gs" });
    t.init(0, 0, 0, { reverbDepth: 0, chorusDepth: 0, variationDepth: 0 });
    eq(t, 1, 127, 1, 127);
    t.wait(480);
    pattern(t);
    t.reset("gs");
    t.init(0, 0, 0, { reverbDepth: 0, chorusDepth: 0, variationDepth: 0 });
    pattern(t);
    await emit(t, "GS EQ Reset Drops EQ");
}

console.log("done: " + OUT);
