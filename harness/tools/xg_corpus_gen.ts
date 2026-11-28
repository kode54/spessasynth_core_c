/**
 * Synthesizes an XG effect corpus: one MIDI per system reverb/chorus type and
 * a set of variation routing tests, since upstream supplies only a handful of
 * XG tests. Run with tsx from harness/:
 *   ../../spessasynth_core/node_modules/.bin/tsx tools/xg_corpus_gen.ts [outDir]
 * Default outDir is the upstream corpus dir so run.mjs grades them.
 */
import * as fs from "node:fs";
import * as path from "node:path";
import { MIDITestMaker } from "../../../spessasynth_core/tests/midi_file/midi_test_maker";
import { MIDIControllers } from "../../../spessasynth_core/src";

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

// A short melodic pattern that excites the effect tail.
function pattern(test: MIDITestMaker) {
    test.note(60, 127).wait(240);
    test.note(64, 110).wait(240);
    test.note(67, 100).wait(240);
    test.note(72, 120).wait(960);
}

const REVERB: [number, number, string][] = [
    [0x01, 0x00, "Hall1"], [0x01, 0x01, "Hall2"], [0x01, 0x06, "HallM"], [0x01, 0x07, "HallL"],
    [0x02, 0x00, "Room1"], [0x02, 0x01, "Room2"], [0x02, 0x02, "Room3"], [0x02, 0x05, "RoomS"],
    [0x02, 0x06, "RoomM"], [0x02, 0x07, "RoomL"], [0x03, 0x00, "Stage1"], [0x03, 0x01, "Stage2"],
    [0x04, 0x00, "Plate"], [0x04, 0x07, "GMPlate"], [0x10, 0x00, "WhiteRoom"],
    [0x11, 0x00, "Tunnel"], [0x13, 0x00, "Basement"]
];
const CHORUS: [number, number, string][] = [
    [0x41, 0x00, "Chorus1"], [0x41, 0x01, "Chorus2"], [0x41, 0x02, "Chorus3"],
    [0x41, 0x03, "GMChorus1"], [0x41, 0x04, "GMChorus2"], [0x41, 0x05, "GMChorus3"],
    [0x41, 0x06, "GMChorus4"], [0x41, 0x07, "FBChorus"], [0x41, 0x08, "Chorus4"],
    [0x42, 0x00, "Celeste1"], [0x42, 0x01, "Celeste2"], [0x42, 0x02, "Celeste3"], [0x42, 0x08, "Celeste4"],
    [0x43, 0x00, "Flanger1"], [0x43, 0x01, "Flanger2"], [0x43, 0x07, "GMFlanger"], [0x43, 0x08, "Flanger3"]
];

for (const [msb, lsb, name] of REVERB) {
    const t = new MIDITestMaker(`XG Synth Reverb ${name}`, { system: "xg" });
    t.init(0, 0, 0, { reverbDepth: 127, chorusDepth: 0, variationDepth: 0 });
    t.xg(0x02, 0x01, 0x00, [msb, lsb]); // reverb type
    t.xg(0x02, 0x01, 0x0c, [100]);       // reverb return
    t.wait(480);
    pattern(t);
    await emit(t, `XG Synth Reverb ${name}`);
}
for (const [msb, lsb, name] of CHORUS) {
    const t = new MIDITestMaker(`XG Synth Chorus ${name}`, { system: "xg" });
    t.init(0, 0, 0, { reverbDepth: 0, chorusDepth: 127, variationDepth: 0 });
    t.xg(0x02, 0x01, 0x20, [msb, lsb]); // chorus type
    t.xg(0x02, 0x01, 0x2c, [100]);       // chorus return
    t.wait(480);
    pattern(t);
    await emit(t, `XG Synth Chorus ${name}`);
}

// Variation connection routing: insertion vs system, with a delay type.
for (const [conn, label] of [[0, "Insertion"], [1, "System"]] as [number, string][]) {
    const t = new MIDITestMaker(`XG Synth Variation ${label}`, { system: "xg" });
    t.init(0, 0, 0, { reverbDepth: 0, chorusDepth: 0, variationDepth: 127 });
    t.xg(0x02, 0x01, 0x40, [0x05, 0x00]); // variation type = Delay L,C,R
    t.xg(0x02, 0x01, 0x5a, [conn]);        // connection
    t.xg(0x02, 0x01, 0x5b, [0]);           // variation part 0
    t.xg(0x02, 0x01, 0x56, [100]);         // variation return
    t.wait(480);
    pattern(t);
    await emit(t, `XG Synth Variation ${label}`);
}

// EFFECT 2 (insertion) units.  Each unit is per-part: the part bound at
// addr3 0x0c renders through the unit instead of dry, so the binding is set
// before the type.  Nothing in upstream's corpus sends addr1 0x03, so this is
// the only coverage of the four units and of xg_route_insertion_sends.
const INSERTION: [number, number, string][] = [
    [0x01, 0x00, "Hall1"], [0x05, 0x00, "DelayLCR"], [0x07, 0x00, "Echo"],
    [0x41, 0x00, "Chorus1"], [0x43, 0x00, "Flanger1"], [0x44, 0x00, "Symphonic"],
    [0x45, 0x00, "Rotary"], [0x46, 0x00, "Tremolo"], [0x47, 0x00, "AutoPan"],
    [0x48, 0x00, "Phaser1"], [0x49, 0x00, "Distortion"], [0x4a, 0x00, "Overdrive"],
    [0x4b, 0x00, "AmpSim"], [0x4c, 0x00, "ThreeBandEQ"], [0x4d, 0x00, "TwoBandEQ"],
    [0x4e, 0x00, "AutoWah"]
];
for (const [msb, lsb, name] of INSERTION) {
    const t = new MIDITestMaker(`XG Insertion ${name}`, { system: "xg" });
    t.init(0, 0, 0, { reverbDepth: 96, chorusDepth: 64, variationDepth: 0 });
    t.xg(0x03, 0, 0x0c, [0]); // unit 0 → part 0
    t.xg(0x03, 0, 0x00, [msb, lsb]);
    t.wait(480);
    pattern(t);
    await emit(t, `XG Insertion ${name}`);
}

// Two parts, only the second bound: part 0 stays dry, part 1 is inserted.
{
    const t = new MIDITestMaker("XG Insertion Part Routing", { system: "xg" });
    t.init(0, 0, 0, { reverbDepth: 96, chorusDepth: 64, variationDepth: 0 });
    t.switchChannel(1);
    t.init(0, 0, 24, { reverbDepth: 96, chorusDepth: 64, variationDepth: 0 });
    t.xg(0x03, 1, 0x0c, [1]); // unit 1 → part 1
    t.xg(0x03, 1, 0x00, [0x49, 0x00]); // DISTORTION
    t.switchChannel(0);
    t.wait(480);
    pattern(t);
    t.switchChannel(1);
    pattern(t);
    await emit(t, "XG Insertion Part Routing");
}

// Parameter forms: the 8-bit block (addr3 0x02..0x0b) and the 14-bit block
// (addr3 0x30..0x42 step 2) both address parameters 0-9 of the unit; here both
// sweep DISTORTION parameter 1, clamped to its range by both engines.
for (const wide of [false, true]) {
    const t = new MIDITestMaker(`XG Insertion Drive ${wide ? "14bit" : "8bit"}`,
        { system: "xg" });
    t.init(0, 0, 0, { reverbDepth: 96, chorusDepth: 64, variationDepth: 0 });
    t.xg(0x03, 0, 0x0c, [0]);
    t.xg(0x03, 0, 0x00, [0x49, 0x00]); // DISTORTION
    for (let i = 0; i <= 16; i++) {
        const value = (i * 127) >> 4;
        if (wide) {
            // 14-bit pair: value = (MSB << 7) | LSB, scaled into 0..16383.
            const v14 = value * 128;
            t.xg(0x03, 0, 0x32, [(v14 >> 7) & 0x7f, v14 & 0x7f]);
        } else {
            t.xg(0x03, 0, 0x03, [value]);
        }
        t.note(48 + i, 120).wait(240);
    }
    await emit(t, `XG Insertion Drive ${wide ? "14bit" : "8bit"}`);
}

// An XG reset drops the unit's type and its part binding, so the part is dry
// again after the reset (upstream DefaultXGInsertion.reset).
{
    const t = new MIDITestMaker("XG Insertion Reset Drops Unit", { system: "xg" });
    t.init(0, 0, 0, { reverbDepth: 96, chorusDepth: 64, variationDepth: 0 });
    t.xg(0x03, 0, 0x0c, [0]);
    t.xg(0x03, 0, 0x00, [0x49, 0x00]);
    t.wait(480);
    pattern(t);
    t.reset("xg");
    t.wait(480);
    pattern(t);
    await emit(t, "XG Insertion Reset Drops Unit");
}

console.log("done: " + OUT);