/**
 * spessasynth.h — Public umbrella header for SpessaSynth Core (C port).
 *
 * Include this single header to access the complete public API.
 *
 * Quick-start example:
 *
 *   #include <spessasynth/spessasynth.h>
 *
 *   int main(void) {
 *       // Load soundfont
 *       SS_File *f = ss_file_open_from_file("bank.sf2");
 *
 *       SS_SoundBank *bank = ss_soundbank_load(f);
 *       ss_file_close(f);
 *
 *       // Load MIDI
 *       f = ss_file_open_from_file("song.mid");
 *       SS_MIDIFile *midi = ss_midi_load(f, "song.mid");
 *       ss_file_close(f);
 *
 *       // Create processor + sequencer
 *       SS_Processor *proc = ss_processor_create(44100, NULL);
 *       ss_processor_load_soundbank(proc, bank, "primary", 0, false);
 *       SS_Sequencer *seq = ss_sequencer_create(proc);
 *       ss_sequencer_load_midi(seq, midi);
 *       ss_sequencer_play(seq);
 *
 *       // Render loop
 *       float buffer[256];
 *       while (!ss_sequencer_is_finished(seq)) {
 *           ss_sequencer_tick(seq, 128);
 *           ss_processor_render_interleaved(proc, buffer, 128);
 *           // ... write interleaved buffer to device
 *       }
 *
 *       ss_sequencer_free(seq);
 *       ss_processor_free(proc);
 *       ss_soundbank_free(bank);
 *       ss_midi_free(midi);
 *   }
 */

#ifndef SPESSASYNTH_H
#define SPESSASYNTH_H

#if __has_include(<spessasynth_core/spessasynth.h>)
#include <spessasynth_core/chorus.h>
#include <spessasynth_core/dattorro.h>
#include <spessasynth_core/delay_line.h>
#include <spessasynth_core/generator_types.h>
#include <spessasynth_core/indexed_byte_array.h>
#include <spessasynth_core/midi.h>
#include <spessasynth_core/reverb.h>
#include <spessasynth_core/riff_chunk.h>
#include <spessasynth_core/sequencer.h>
#include <spessasynth_core/soundbank.h>
#include <spessasynth_core/synth.h>
#else
#include "midi/midi.h"
#include "sequencer/sequencer.h"
#include "soundbank/generator_types.h"
#include "soundbank/soundbank.h"
#include "synthesizer/dsp/chorus.h"
#include "synthesizer/dsp/dattorro.h"
#include "synthesizer/dsp/delay_line.h"
#include "synthesizer/dsp/reverb.h"
#include "synthesizer/synth.h"
#include "utils/indexed_byte_array.h"
#include "utils/riff_chunk.h"
#endif

#if defined(_MSC_VER) && __has_include("spessasynth_exports.h")
#include "spessasynth_exports.h"
#elif !defined(SPESSASYNTH_EXPORTS)
#define SPESSASYNTH_EXPORTS
#endif

/* ── WAV writer ──────────────────────────────────────────────────────────── */

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
	bool normalize_audio;
	float loop_start_seconds; /* 0 to disable */
	float loop_end_seconds;
	char title[256];
	char artist[256];
	char album[256];
	char comment[256];
} SS_WavWriteOptions;

/**
 * Encode interleaved or separated float buffers as a 16-bit PCM WAV.
 * channels[] is an array of num_channels float buffers, each of num_samples.
 * The returned buffer is heap-allocated; caller must free() it.
 * Returns true on success.
 */
bool SPESSASYNTH_EXPORTS ss_wav_write(const float *const *channels,
                                      uint32_t num_channels,
                                      uint32_t num_samples,
                                      uint32_t sample_rate,
                                      const SS_WavWriteOptions *opts,
                                      uint8_t **out_data,
                                      size_t *out_size);

#ifdef __cplusplus
}
#endif

#endif /* SPESSASYNTH_H */
