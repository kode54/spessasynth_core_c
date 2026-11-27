/**
 * Dumps upstream ControllerMatrix outputs for a few configurations as C
 * array literals, to build the expected values of matrix_test.c.
 * Run: tsx tools/matrix_gen.ts   (from harness/)
 */
import { ControllerMatrix } from "../../../spessasynth_core/src/synthesizer/audio_engine/channel/controller_matrix";
import { MatrixDestinations as D } from "../../../spessasynth_core/src/synthesizer/audio_engine/channel/enums";

const controllers = new Int16Array(128);
const poly = new Uint8Array(128);

function dump(name: string, m: ControllerMatrix) {
    m.recompute(controllers, { pitchWheel: 8192, pressure: 0, cc1: 16, cc2: 17 } as any, poly);
    const row = Array.from(m.outputs.slice(128 * 11, 128 * 11 + 11));
    console.log(`/* ${name} */ { ${row.map((x) => x.toFixed(6)).join(", ")} },`);
}

// 1. GS mod wheel -> pitch +24 semitones, cutoff +half, amplitude +half
{
    const m = new ControllerMatrix();
    m.setCell("gs", 0, D.pitch, 88); // +24
    m.setCell("gs", 0, D.cutoff, 96);
    m.setCell("gs", 0, D.amplitude, 96);
    controllers[1] = 127 << 7;
    dump("gs modwheel full", m);
}
// 2. XG amplitude (dB rules) and LFO1 pitch depth
{
    const m = new ControllerMatrix();
    m.setCell("xg", 0, D.amplitude, 0); // -100%
    m.setCell("xg", 0, D.lfo1Pitch, 127);
    controllers[1] = 64 << 7;
    dump("xg half", m);
}
// 3. vibrato rate CC76 offset
{
    const m = new ControllerMatrix();
    m.setCell("gs", 0, D.lfo1Pitch, 64);
    controllers[1] = 0;
    controllers[76] = 16383;
    dump("vib rate max", m);
}
// 4. inactive (neutral) -> all zero
{
    const m = new ControllerMatrix();
    controllers[1] = 127 << 7;
    controllers[76] = 8192;
    dump("neutral", m);
}