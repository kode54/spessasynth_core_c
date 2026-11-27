#!/usr/bin/env node
/**
 * Writes the MIDI scenarios from upstream's tests/midi/port_routing_test.ts
 * (commit 64d744d, "Rework MIDI Port routing") into out-port-routing/, for
 * render comparison and the C port_routing_test tool.
 *
 * Scenarios 9/10/13 (usedChannels / copy semantics on port 9) are skipped:
 * the C loader folds ports into [0, SS_MIDI_PORT_COUNT), so port 9 routes
 * differently by design.
 *
 * Run: node tools/port_routing_gen.mjs   (from harness/)
 */
import * as fs from "node:fs/promises";
import * as path from "node:path";
import { fileURLToPath } from "node:url";
import {
    MIDIBuilder,
    MIDIMessageTypes,
    MIDIUtils
} from "../../../spessasynth_core/src";

const HERE = path.dirname(fileURLToPath(import.meta.url));
const OUT = path.join(HERE, "..", "out-port-routing");
await fs.mkdir(OUT, { recursive: true });

const port = (m, track, ticks, p) =>
    m.addEvent(ticks, track, MIDIMessageTypes.midiPort, [p]);

const drumMap = (channel, value) =>
    MIDIUtils.fromAnalyzedMessage(
        { type: "Channel MIDI Param", channel, parameter: "drumMap", value },
        { ticks: 0, preferredSystem: "gs" }
    );

async function write(name, m) {
    m.flush();
    const bin = m.writeMIDI();
    await fs.writeFile(path.join(OUT, name), Buffer.from(bin));
    console.log(`wrote ${name}`);
}

// 1. MuseScore: channel setup on a note-less track, port event after it.
{
    const m = new MIDIBuilder({ name: "ports", format: 1 });
    m.addTrack("A notes", 0);
    m.noteOn(0, 1, 0, 60, 100);
    m.noteOff(240, 1, 0, 60);
    m.addTrack("B setup", 1);
    m.programChange(0, 2, 3, 6);
    const setup = m.tracks[2];
    const portIndex = setup.events.findIndex(
        (e) => e.statusByte === MIDIMessageTypes.midiPort
    );
    const portEvent = setup.events[portIndex];
    setup.deleteEvent(portIndex);
    setup.pushEvents(portEvent);
    m.addTrack("B notes", 1);
    m.noteOn(0, 3, 3, 60, 100);
    m.noteOff(240, 3, 3, 60);
    await write("pr01_musescore.mid", m);
}

// 2. A port without notes: voice messages and part SysEx dropped, but its
// reset still resets the whole device. Device-control track on port 12.
{
    const m = new MIDIBuilder({ name: "ports", format: 1 });
    port(m, 0, 0, 0);
    m.tracks[0].pushEvents(MIDIUtils.reset(0, "gs"), ...drumMap(10, 2));
    port(m, 0, 0, 1);
    m.tracks[0].pushEvents(MIDIUtils.reset(0, "gs"), ...drumMap(10, 1));
    port(m, 0, 0, 0);
    m.addTrack("A notes", 0);
    m.noteOn(480, 1, 10, 36, 100);
    m.noteOff(720, 1, 10, 36);
    m.addTrack("Effect Control", 12);
    m.programChange(0, 2, 0, 40);
    await write("pr02_noteless_reset.mid", m);
}

// 3. A track switching ports: first port gets the first offset.
{
    const m = new MIDIBuilder({ name: "ports", format: 1 });
    m.addTrack("switch", 0);
    m.programChange(0, 1, 2, 10);
    m.noteOn(0, 1, 2, 60, 100);
    m.noteOff(240, 1, 2, 60);
    port(m, 1, 480, 1);
    m.programChange(480, 1, 2, 20);
    m.noteOn(480, 1, 2, 62, 100);
    m.noteOff(720, 1, 2, 62);
    await write("pr03_switch.mid", m);
}

// 4. An empty MIDI Port event does not mute the rest of its track.
{
    const m = new MIDIBuilder({ name: "ports", format: 1 });
    m.addTrack("notes", 0);
    m.noteOn(0, 1, 0, 60, 100);
    m.noteOff(240, 1, 0, 60);
    m.addEvent(300, 1, MIDIMessageTypes.midiPort, []);
    m.programChange(480, 1, 0, 30);
    m.noteOn(480, 1, 0, 62, 100);
    m.noteOff(720, 1, 0, 62);
    await write("pr04_empty_port.mid", m);
}

// 5. External playback: a note-less port only sends fully global SysEx.
{
    const m = new MIDIBuilder({ name: "ports", format: 1 });
    port(m, 0, 0, 1);
    m.tracks[0].pushEvents(MIDIUtils.reset(0, "gs"), ...drumMap(10, 2));
    m.addTrack("A notes", 0);
    m.noteOn(480, 1, 0, 60, 100);
    m.noteOff(720, 1, 0, 60);
    m.addTrack("B controls", 1);
    m.programChange(0, 2, 0, 40);
    await write("pr05_external.mid", m);
}

// 6. No note track names a port: the setup track's port says nothing about
// routing, its setup reaches the notes.
{
    const m = new MIDIBuilder({ name: "ports", format: 1 });
    m.addTrack("setup", 1);
    m.programChange(0, 1, 0, 40);
    m.addTrack("piano", 0);
    const piano = m.tracks[2];
    piano.deleteEvent(
        piano.events.findIndex(
            (e) => e.statusByte === MIDIMessageTypes.midiPort
        )
    );
    m.noteOn(0, 2, 0, 60, 100);
    m.noteOff(240, 2, 0, 60);
    await write("pr06_setup_noport.mid", m);
}

// 7. A track without a port event uses the lowest port that plays notes,
// not a starting port a track switched away from before its notes.
{
    const m = new MIDIBuilder({ name: "ports", format: 1 });
    m.addTrack("starts on 0, plays on 1", 0);
    port(m, 1, 0, 1);
    m.noteOn(0, 1, 0, 60, 100);
    m.noteOff(240, 1, 0, 60);
    m.addTrack("port 2", 2);
    m.noteOn(0, 2, 1, 62, 100);
    m.noteOff(240, 2, 1, 62);
    m.addTrack("no port", 0);
    const noPort = m.tracks[3];
    noPort.deleteEvent(
        noPort.events.findIndex(
            (e) => e.statusByte === MIDIMessageTypes.midiPort
        )
    );
    m.noteOn(0, 3, 2, 64, 100);
    m.noteOff(240, 3, 2, 64);
    await write("pr07_default_port.mid", m);
}

// 8. A stray port event after the last note reserves no channels.
{
    const m = new MIDIBuilder({ name: "ports", format: 1 });
    m.addTrack("notes", 0);
    m.noteOn(0, 1, 0, 60, 100);
    m.noteOff(240, 1, 0, 60);
    port(m, 1, 480, 1);
    await write("pr08_stray.mid", m);
}

// 12. A soft loop jump puts the tracks back on the ports they have at the
// loop start.
{
    const m = new MIDIBuilder({ name: "ports", format: 1 });
    m.addTrack("switching", 0);
    m.controllerChange(5, 1, 0, 111, 0);
    m.programChange(10, 1, 0, 10);
    m.noteOn(20, 1, 0, 60, 100);
    m.noteOff(500, 1, 0, 60);
    port(m, 1, 960, 1);
    m.programChange(970, 1, 0, 30);
    m.noteOn(980, 1, 0, 62, 100);
    m.noteOff(1440, 1, 0, 62);
    await write("pr12_softloop.mid", m);
}

// 14. A track whose only notes have velocity 0 does not count as playing.
{
    const m = new MIDIBuilder({ name: "ports", format: 1 });
    m.addTrack("note offs only", 3);
    m.addEvent(240, 1, MIDIMessageTypes.noteOn, [60, 0]);
    m.addTrack("setup", 1);
    m.programChange(0, 2, 0, 40);
    m.addTrack("piano", 0);
    const piano = m.tracks[3];
    piano.deleteEvent(
        piano.events.findIndex(
            (e) => e.statusByte === MIDIMessageTypes.midiPort
        )
    );
    m.noteOn(0, 3, 0, 60, 100);
    m.noteOff(240, 3, 0, 60);
    await write("pr14_vel0.mid", m);
}

console.log(`done: ${OUT}`);