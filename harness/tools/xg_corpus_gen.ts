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

console.log("done: " + OUT);