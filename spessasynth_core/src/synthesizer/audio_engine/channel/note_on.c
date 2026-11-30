/**
 * note_on.c
 * Per-MIDI-channel note on handler
 * Port of note_on.ts, separated from midi_channel.c.
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>
#if __has_include(<spessasynth_core/spessasynth.h>)
#include <spessasynth_core/midi_enums.h>
#include <spessasynth_core/random.h>
#include <spessasynth_core/synth.h>
#else
#include "spessasynth/midi/midi_enums.h"
#include "spessasynth/utils/random.h"
#include "spessasynth/synthesizer/synth.h"
#endif

extern double ss_portamento_time_to_seconds(double portamento_time, double distance);
extern void ss_channel_exclusive_release(SS_MIDIChannel *ch, int note, double time);
extern void ss_channel_remove_finished_voices(SS_MIDIChannel *ch);
extern void ss_voice_compute_modulators(SS_Voice *v, const SS_MIDIChannel *ch,
                                        double time);
extern void ss_volume_envelope_recalculate(SS_Voice *v,
                                           SS_VolumeEnvelope *env,
                                           const int16_t *mod_gens,
                                           int target_key,
                                           bool is_in_release,
                                           double release_start_time,
                                           double start_time);
extern void ss_modulation_envelope_recalculate(SS_ModulationEnvelope *env,
                                               const SS_ModulationEnvelopeGens *gens,
                                               const int16_t *mod_gens,
                                               int midi_note,
                                               bool is_in_release,
                                               double release_start_time,
                                               double start_time);
extern void ss_voice_exclusive_release(SS_Voice *v, double current_time);
extern void ss_channel_kill_note(SS_MIDIChannel *ch, int note, int release_time, double time);

/* Upstream's killNote default: -12000 timecents, a near-instant release. */
#define KILL_NOTE_RELEASE_TIME (-12000)
extern double ss_timecents_to_seconds(int tc);

static long clamp_long(long val, long min, long max) {
	if(val < min) return min;
	if(val > max) return max;
	return val;
}

/* ── Voice allocation ────────────────────────────────────────────────────── */

#define VOICE_GROW_BY 16

static bool channel_add_voice(SS_MIDIChannel *ch, SS_Voice *v) {
	if(ch->voice_count >= ch->voice_capacity) {
		size_t new_cap = ch->voice_capacity + VOICE_GROW_BY;
		SS_Voice **tmp = (SS_Voice **)realloc(ch->voices,
		                                      new_cap * sizeof(SS_Voice *));
		if(!tmp) return false;
		ch->voices = tmp;
		ch->voice_capacity = new_cap;
	}
	ch->voices[ch->voice_count++] = v;
	return true;
}

/* ── Voice cap / stealing ────────────────────────────────────────────────── */

/*
 * Stealing priority for a voice: higher means more important / keep longer.
 * Mirrors SynthesizerCore.assignVoicePriorities() in spessasynth_core: drums
 * are favored, released and quiet voices are the first to go, while louder
 * and younger voices (earlier volume-envelope stage) are kept.
 */
static float voice_steal_priority(const SS_Voice *v, bool drum_channel) {
	float p = 0.0f;
	if(drum_channel) p += 5.0f;          /* percussion is important */
	if(v->is_in_release) p -= 10.0f;     /* already released: expendable */
	p += (float)v->velocity / 25.0f;     /* louder note (0..~5): keep */
	p -= (float)v->volume_env.state;     /* later envelope stage: drop sooner */
	p -= (float)v->volume_env.attenuation_cb / 200.0f; /* quieter: drop sooner */
	return p;
}

/*
 * Enforces the global voice cap.  Once the number of active voices across all
 * channels has reached the cap, the lowest-priority voice is silenced to make
 * room for the one about to start.  The layers already placed by the current
 * note-on (own_ch->voices[own_start..]) are spared so a multi-layer note-on
 * cannot cannibalize itself; voices from earlier note-ons — even at the same
 * timestamp — remain fair game.  With auto-allocation enabled the cap is
 * advisory and nothing is stolen.
 */
static void enforce_voice_cap(SS_Processor *proc, double time,
                              const SS_MIDIChannel *own_ch, size_t own_start) {
	(void)time;
	const int cap = proc->system_params.voice_cap;
	if(cap <= 0 || proc->system_params.auto_allocate_voices) return;

	int active = 0;
	SS_Voice *lowest = NULL;
	float lowest_priority = 0.0f;
	for(int ci = 0; ci < proc->channel_count; ci++) {
		SS_MIDIChannel *ch = proc->midi_channels[ci];
		if(!ch) continue;
		for(size_t vi = 0; vi < ch->voice_count; vi++) {
			SS_Voice *v = ch->voices[vi];
			if(!v->is_active) continue;
			active++;
			/* Never steal a layer started by the in-progress note-on. */
			if(ch == own_ch && vi >= own_start) continue;
			const float p = voice_steal_priority(v, ch->drum_channel);
			if(!lowest || p < lowest_priority) {
				lowest = v;
				lowest_priority = p;
			}
		}
	}
	/* Silenced voices stop rendering immediately and are reaped by
	 * ss_channel_remove_finished_voices(), which returns them to the pool. */
	if(active >= cap && lowest)
		lowest->is_active = false;
}

/* The sequence belongs to the processor, so panning is reproducible per
 * synthesizer rather than per program.  A channel with no processor attached
 * is degenerate but must not crash; it gets its own state. */
static double channel_random(SS_MIDIChannel *ch) {
	static uint32_t orphan_state = SS_RANDOM_DEFAULT_SEED;
	return ss_random_next(ch->synth ? &ch->synth->random_state : &orphan_state);
}

/* ── Note on ─────────────────────────────────────────────────────────────── */

void ss_channel_note_on(SS_MIDIChannel *ch, int note, int vel, double time) {
	ss_channel_note_on_ex(ch, note, vel, time, true);
}

/* emit is false for the mono-mode fallback retrigger: that note-on is a
 * consequence of a note-off, not a new one, so it must not consume a new
 * note id — the note-off still pending for it has to keep matching. */
void ss_channel_note_on_ex(SS_MIDIChannel *ch, int note, int vel, double time, bool emit) {
	if(vel < 1) {
		ss_channel_note_off(ch, note, time);
		return;
	}
	if(vel > 127) vel = 127;

	if(!ch->preset) return;
	if(ch->system_params.is_muted) return;

	/* Apply Velocity Sense and clamp.  The incoming velocity is scaled by
	 * depth/64 and shifted by (offset - 64) * 2; both default to 64, which
	 * leaves the velocity untouched.  The raw velocity is still what mono
	 * mode remembers, matching upstream. */
	int real_vel = (int)floor((double)vel *
	                              ((double)ch->midi_params.velocity_sense_depth / 64.0) +
	                          ((double)ch->midi_params.velocity_sense_offset - 64.0) * 2.0);
	if(real_vel < 0) real_vel = 0;
	if(real_vel > 127) real_vel = 127;

	/* current_key_shift folds in the global system/MIDI and channel
	 * system/MIDI key shifts (see ss_channel_update_internal_params). The
	 * GS/XG SysEx key shift is the channel MIDI key shift parameter. */
	int sound_bank_note = (int)(note + ch->current_key_shift);

	if(sound_bank_note > 127 || sound_bank_note < 0) {
		return;
	}

	/* Portamento */
	/* Not implemented correctly */
	const int previous_note = ch->last_note;
	const bool portamento_enabled = ch->portamento_force || ch->midi_controllers[SS_MIDCON_PORTAMENTO_ON_OFF] >= 8192;

	/* 14-bit MIDI CC -> 7-bit value */
	const int portamento_time = ch->midi_controllers[SS_MIDCON_PORTAMENTO_TIME] >> 7;

	const bool can_apply_portamento = portamento_enabled && /* Enabled? */
		!ch->drum_channel && /* Not a drum channel? */
		previous_note >= 0 && /* Valid note? */
		previous_note != note && /* Not the same note? */
		portamento_time > 0; /* Non-instant time? */

	int porta_from_key = -1;
	double porta_time = 0;

	if(can_apply_portamento) {
		const int key_distance = abs(note - previous_note);
		porta_from_key = previous_note;
		porta_time = ss_portamento_time_to_seconds((double)portamento_time, (double)key_distance);
		ch->portamento_force = false;
	}

	/* Always track the last note, even if portamento isn't applied.
	 * See: https://github.com/spessasus/spessasynth_core/issues/77
	 */
	ch->last_note = note;

	if(note >= 0 && note < 128) ch->playing_notes[note] = true;

	/* Mono mode: cut only the note that was sounding, and remember this one
	 * so a later note-off knows whether to fall back to a held note. */
	if(!ch->midi_params.poly_mode) {
		if(ch->last_mono_note >= 0 && ch->last_mono_note != note) {
			ss_channel_kill_note(ch, ch->last_mono_note, KILL_NOTE_RELEASE_TIME, time);
		}
		ch->last_mono_note = note;
		ch->last_mono_velocity = vel;
	}

	const uint32_t note_id = (note >= 0 && note < 128)
	                             ? (emit ? ch->note_on_id[note]++ : ch->note_on_id[note])
	                             : 0;

	/* Drum parameter checks */
	int drum_filter_cutoff = -1;
	int drum_filter_resonance = -1;
	double drum_pitch_offset = 0.0;
	double drum_reverb_send = 1.0;
	double drum_chorus_send = 1.0;
	double drum_delay_send = 1.0;
	double drum_gain = 1.0;
	int drum_exclusive_override = 0;
	bool pan_override_active = false;
	double pan_override = 0.0; /* upstream: let panOverride = 0 */

	/* Upstream applies the channel's random pan before the drum block, so a
	 * drum channel whose key sits at the default pan still pans randomly; the
	 * drum block only overrides it when the key asks for something. */
	if(ch->midi_params.random_pan) {
		pan_override = round(channel_random(ch) * 1000.0 - 500.0);
		pan_override_active = true;
	}

	if(ch->drum_channel) {
		const SS_DrumParameters *dp = &ch->drum_params[note];
		if(!dp->rx_note_on) return;

		drum_pitch_offset = dp->pitch;
		drum_exclusive_override = (int)dp->exclusive_class;
		drum_filter_cutoff = dp->filter_cutoff;
		drum_filter_resonance = dp->filter_resonance;
		drum_reverb_send = dp->reverb_gain;
		drum_chorus_send = dp->chorus_gain;
		drum_delay_send = dp->delay_gain;
		/* Upstream arms the GS delay from the key's own variation send, so a
		 * user drum setup that sends to delay works without CC#94 moving. */
		if(ch->synth && drum_delay_send > 0) ch->synth->delay_active = true;
		drum_gain = dp->gain;
		const int drum_pan = dp->pan - 64;

		/* Drum pan override: 0=random, 64=channel default, else override */
		if(drum_pan != 0) {
			if(drum_pan == -64) {
				/* Random pan [-500, 500] */
				pan_override = (float)round(channel_random(ch) * 1000.0 - 500.0);
				pan_override_active = true;
			} else {
				double ch_pan = (double)(ch->midi_controllers[SS_MIDCON_PAN] >> 7) - 64.0;
				double target = (double)drum_pan + ch_pan;
				if(target < -63.0) target = -63.0;
				if(target > 63.0) target = 63.0;
				pan_override = (target / 63.0) * 500.0;
				pan_override_active = true;
			}
		}
	}

	const int program = ch->preset->program;
	int tune = -1;
	if(ch->synth &&
	   ch->synth->tunings &&
	   ch->synth->tunings[program]) {
		tune = ch->synth->tunings[program][note].midi_note;
	}
	if(tune >= 0) {
		sound_bank_note = tune;
	}

	/* Monophonic retrigger: the per-channel system override falls back to
	 * the global system parameter when unset. */
	const int8_t mono_retrig = ch->system_params.monophonic_retrigger;
	const bool monophonic_retrigger = (mono_retrig != SS_PARAM_UNSET)
	                                  ? (mono_retrig != 0)
	                                  : (ch->synth && ch->synth->system_params.monophonic_retrigger);
	if(monophonic_retrigger || ch->midi_params.assign_mode == 0) {
		/* killNote, not an exclusive release: it cuts the note with a -12000
		 * timecent release and clears the note's on/off id pairing, so the
		 * note-on that follows starts a fresh pair.  An exclusive release
		 * leaves both the longer tail and the old ids behind. */
		ss_channel_kill_note(ch, note, KILL_NOTE_RELEASE_TIME, time);
	}

	SS_Processor *proc = ch->synth;

	/* A user kit key sounds the preset its binding points at, at the bound key,
	 * like upstream's UserDrumSet.getVoiceParameters.  A missing binding, or one
	 * that points back at a user kit, falls back to the standard kit; a fallback
	 * that is itself a user kit leaves the key silent.  The kit preset has no
	 * zones, so nothing sounds unless the binding resolves. */
	SS_BasicPreset *note_preset = ch->preset;
	const int user_kit = ss_preset_user_drum_set(proc, note_preset);
	if(user_kit >= 0) {
		const SS_UserDrumKey *b = &proc->user_drum_sets[user_kit].keys[note];
		SS_BasicPreset *src = ss_processor_resolve_preset(proc, ch->channel_number,
		                                                  b->program, 0, b->source_drum_set, true);
		if(!src || ss_preset_user_drum_set(proc, src) >= 0) {
			src = ss_processor_resolve_preset(proc, ch->channel_number, 0, 0, 0, true);
			if(ss_preset_user_drum_set(proc, src) >= 0) src = NULL;
		}
		note_preset = src;
		if(src) sound_bank_note = b->source_note;
	}

	/* Get synthesis data for this (note, velocity).
	 * Upstream resolves through its cached getVoicesForPreset, so a *user kit*
	 * keeps playing the samples resolved at the key's first use (with whatever
	 * binding was active then) until a program change commits the kit and
	 * purges that cache -- DT1 user drum writes alone do not retune audible
	 * notes.  Mirror it: store the resolved array per (kit, key, velocity);
	 * silent resolutions cache a non-NULL zero-count sentinel so they too
	 * persist across binding changes. */
	SS_SynthesisData *synth_data = NULL;
	size_t sd_count = 0;
	bool sd_cached = false;
	if(user_kit >= 0 && note >= 0 && note < 128) {
		SS_SynthesisData **slot = &proc->user_drum_voice_cache[user_kit][note][real_vel];
		if(*slot) {
			synth_data = *slot;
			sd_count = proc->user_drum_voice_cache_count[user_kit][note][real_vel];
			sd_cached = true;
		} else {
			if(note_preset)
				sd_count = ss_preset_get_synthesis_data(note_preset, sound_bank_note, real_vel, &synth_data);
			if(!synth_data) synth_data = (SS_SynthesisData *)calloc(1, sizeof(SS_SynthesisData));
			if(synth_data && sd_count <= UINT16_MAX) {
				*slot = synth_data;
				proc->user_drum_voice_cache_count[user_kit][note][real_vel] = (uint16_t)sd_count;
				sd_cached = true;
			}
			/* Otherwise (absurd zone count, or allocation failure): stay
			 * uncached and free the fresh array at the end like before. */
		}
	} else if(note_preset) {
		sd_count = ss_preset_get_synthesis_data(note_preset, sound_bank_note, real_vel, &synth_data);
	}

	/* Voices appended below belong to this note-on; the cap enforcement
	 * must never steal them back. */
	const size_t own_voices_start = ch->voice_count;

	for(size_t si = 0; si < sd_count; si++) {
		SS_SynthesisData *sd = &synth_data[si];
		SS_BasicSample *samp = sd->sample;
		if(!samp) continue;

		/* Decode sample data lazily */
		if(!ss_sample_decode(samp)) continue;
		if(!samp->audio_data || samp->audio_data_length == 0) continue;

		/* Generator array is fully resolved by ss_preset_get_synthesis_data:
		 * defaults + inst layer + preset summed + EMU attenuation applied. */
		int16_t generators[SS_GEN_COUNT];
		memcpy(generators, sd->generators, sizeof(generators));

		int target_key = sound_bank_note;
		if(generators[SS_GEN_KEYNUM] > -1)
			target_key = generators[SS_GEN_KEYNUM];

		/* Build AudioSample.
		 * sample_start / end_adjustment are pre-baked address-offset fixups
		 * applied at zone construction time (SF2 gens 0/4 and 1/12). */
		SS_AudioSample audio;
		memset(&audio, 0, sizeof(audio));
		audio.sample_data = samp->audio_data + samp->sample_start;
		audio.sample_data_len = (samp->audio_data_length > samp->sample_start) ? samp->audio_data_length - samp->sample_start : 0;
		audio.loop_start = samp->loop_start;
		audio.loop_end = samp->loop_end;

		int root_key = samp->original_key;
		if(generators[SS_GEN_OVERRIDING_ROOT_KEY] > -1) {
			root_key = generators[SS_GEN_OVERRIDING_ROOT_KEY];
		}
		audio.root_key = root_key;

		{
			int32_t end_frame = (samp->audio_data_length > 0) ? (int32_t)(samp->audio_data_length - 1) + samp->end_adjustment : 0;
			audio.end = (end_frame > 0) ? (size_t)end_frame : 0;
		}
		audio.looping_mode = (SS_SampleLoopingMode)generators[SS_GEN_SAMPLE_MODES];
		audio.turn = SS_ALTERNATING_OFF;
		audio.is_looping = (audio.looping_mode == SS_LOOP_LOOP ||
		                    audio.looping_mode == SS_LOOP_LOOP_RELEASE ||
		                    audio.looping_mode == SS_LOOP_ALTERNATING);
		/* audio.has_looped = false; */

		/* Playback step */
		uint32_t sr = proc ? proc->sample_rate : 44100;
		audio.playback_step = (double)samp->sample_rate / (double)sr * pow(2.0, (double)samp->pitch_correction / 1200.0);

		/* Velocity override */
		int voice_vel = real_vel;
		if(generators[SS_GEN_VELOCITY] > -1)
			voice_vel = generators[SS_GEN_VELOCITY];

		SS_Voice *voice = ss_voice_create(proc, sr, note_preset, &audio, note, voice_vel,
		                                  time, target_key, sound_bank_note,
		                                  generators,
		                                  sd->modulators, sd->mod_count);
		if(!voice) continue;

		/* Apply drum / random-pan parameters */
		voice->pitch_offset = drum_pitch_offset;
		voice->reverb_send = drum_reverb_send;
		voice->chorus_send = drum_chorus_send;
		voice->delay_send = drum_delay_send;
		/* Upstream voiceGain = (level / 120)^2; drum_gain stores level / 120. */
		voice->gain *= drum_gain * drum_gain;
		voice->override_pan_active = pan_override_active;
		if(pan_override_active) {
			voice->override_pan = pan_override;
		} else {
			voice->override_pan = 0;
		}
		if(drum_exclusive_override != 0)
			voice->exclusive_class = drum_exclusive_override;

		/* Apply channel generator overrides (AWE32/sysex) to voice base generators */
		if(ch->generator_overrides_enabled) {
			for(int g = 0; g < SS_GEN_COUNT; g++) {
				if(ch->generator_overrides[g] != GENERATOR_OVERRIDE_NO_CHANGE_VALUE)
					voice->generators[g] = ch->generator_overrides[g];
			}
		}

		/* Apply the drum overrides */
		int16_t backup_brightness = ch->midi_controllers[SS_MIDCON_BRIGHTNESS];
		int16_t backup_filter_resonance = ch->midi_controllers[SS_MIDCON_FILTER_RESONANCE];

		if(drum_filter_cutoff != -1) {
			ch->midi_controllers[SS_MIDCON_BRIGHTNESS] = drum_filter_cutoff << 7;
		}
		if(drum_filter_resonance != -1) {
			ch->midi_controllers[SS_MIDCON_FILTER_RESONANCE] = drum_filter_resonance << 7;
		}

		/* Compute initial modulators */
		ss_voice_compute_modulators(voice, ch, time);

		ch->midi_controllers[SS_MIDCON_BRIGHTNESS] = backup_brightness;
		ch->midi_controllers[SS_MIDCON_FILTER_RESONANCE] = backup_filter_resonance;

		/* Initialize panning now that modulators have calculated it. The
		 * override wins when set, else the modulated pan generator, clamped
		 * to -500..500 (upstream: panOverride || modulatedGenerators[pan]). */
		double init_pan = (pan_override != 0.0)
		                      ? pan_override
		                      : (double)voice->modulated_generators[SS_GEN_PAN];
		if(init_pan < -500.0) init_pan = -500.0;
		if(init_pan > 500.0) init_pan = 500.0;
		voice->current_pan = init_pan;

		/* Delayed voice start (SFe 4.0 §7.1.1 #87): everything below runs from
		 * the delayed start time; -32768 (the default) is zero time. The value
		 * is read once here at the note on (its modulators are then frozen). */
		voice->start_time += ss_timecents_to_seconds(voice->modulated_generators[SS_GEN_DELAY_VOICE]);
		const double voice_start = voice->start_time;

		/* Recalculate the envelopes */
		ss_volume_envelope_recalculate(voice, &voice->volume_env, voice->modulated_generators, voice->target_key, voice->is_in_release, voice->release_start_time, voice_start);
		ss_modulation_envelope_recalculate(&voice->modulation_env, &SS_MOD_ENV_GENERATORS, voice->modulated_generators, voice->target_key, voice->is_in_release, voice->release_start_time, voice_start);
		ss_modulation_envelope_recalculate(&voice->mod_env2, &SS_MOD_ENV_2_GENERATORS, voice->modulated_generators, voice->target_key, voice->is_in_release, voice->release_start_time, voice_start);

		/* Calculate LFO start times */
		voice->vib_lfo_start_time = voice_start + ss_timecents_to_seconds(voice->modulated_generators[SS_GEN_DELAY_VIB_LFO]);
		voice->mod_lfo_start_time = voice_start + ss_timecents_to_seconds(voice->modulated_generators[SS_GEN_DELAY_MOD_LFO]);

		/* LFO fade-in and start phase (SFe). -32768 fade is zero time. */
		voice->vib_lfo_fade = ss_timecents_to_seconds(voice->modulated_generators[SS_GEN_FADE_VIB_LFO]);
		voice->mod_lfo_fade = ss_timecents_to_seconds(voice->modulated_generators[SS_GEN_FADE_MOD_LFO]);
		voice->vib_lfo_phase += (voice->modulated_generators[SS_GEN_VIB_LFO_START_PHASE] % 360) / 360.0;
		if(voice->vib_lfo_phase >= 1.0) voice->vib_lfo_phase -= 1.0;
		voice->mod_lfo_phase += (voice->modulated_generators[SS_GEN_MOD_LFO_START_PHASE] % 360) / 360.0;
		if(voice->mod_lfo_phase >= 1.0) voice->mod_lfo_phase -= 1.0;

		/* Modulate sample offsets (these are not real time) */
		const signed long cursorStartOffset =
		voice->modulated_generators[SS_GEN_START_ADDRS_OFFSET] +
		voice->modulated_generators[SS_GEN_START_ADDRS_COARSE_OFFSET] *
		32768;
		const signed long endOffset =
		voice->modulated_generators[SS_GEN_END_ADDR_OFFSET] +
		voice->modulated_generators[SS_GEN_END_ADDRS_COARSE_OFFSET] *
		32768;
		const signed long loopStartOffset =
		voice->modulated_generators[SS_GEN_STARTLOOP_ADDRS_OFFSET] +
		voice->modulated_generators[SS_GEN_STARTLOOP_ADDRS_COARSE_OFFSET] *
		32768;
		const signed long loopEndOffset =
		voice->modulated_generators[SS_GEN_ENDLOOP_ADDRS_OFFSET] +
		voice->modulated_generators[SS_GEN_ENDLOOP_ADDRS_COARSE_OFFSET] *
		32768;

		/* Clamp the sample offsets.
		 *
		 * end, loop_start and loop_end are all exclusive bounds, so they
		 * clamp against the sample length itself; only the cursor, which
		 * indexes real data, clamps to the last valid sample. */
		const signed long endExclusive = (long)audio.sample_data_len;
		voice->sample.cursor = clamp_long(cursorStartOffset, 0, endExclusive - 1);
		voice->sample.end = clamp_long(endExclusive + endOffset, 0, endExclusive);
		voice->sample.loop_start = clamp_long((long)audio.loop_start + loopStartOffset, 0, endExclusive);
		voice->sample.loop_end = clamp_long((long)audio.loop_end + loopEndOffset, 0, endExclusive);

		// Swap loops if needed
		if(voice->sample.loop_end < voice->sample.loop_start) {
			const size_t temp = voice->sample.loop_start;
			voice->sample.loop_start = voice->sample.loop_end;
			voice->sample.loop_end = temp;
		}
		if(
		voice->sample.loop_end - voice->sample.loop_start < 1 && /* Disable loop if enabled */
		/* Don't disable on release mode. Testcase:
		 * https://github.com/spessasus/SpessaSynth/issues/174
		 */
		(voice->sample.looping_mode == SS_LOOP_LOOP || voice->sample.looping_mode == SS_LOOP_LOOP_RELEASE ||
		 voice->sample.looping_mode == SS_LOOP_ALTERNATING)) {
			voice->sample.looping_mode = SS_LOOP_NONE;
		}
		/* An alternating loop plays as a forward loop through the turn and back,
		 * without repeating the turn points. One point long, it is the same as a
		 * forward loop. The doubled loop_end is virtual: indices past the turn
		 * read their reflection (see wavetable_oscillator.c). */
		voice->sample.turn = SS_ALTERNATING_OFF;
		if(voice->sample.looping_mode == SS_LOOP_ALTERNATING &&
		   voice->sample.loop_end > voice->sample.loop_start + 1) {
			const size_t loop_len = voice->sample.loop_end - voice->sample.loop_start;
			voice->sample.turn = (int)(voice->sample.loop_end - 1);
			voice->sample.loop_end = voice->sample.loop_start + (loop_len - 1) * 2;
		}
		voice->sample.is_looping = (voice->sample.looping_mode == SS_LOOP_LOOP ||
		                            voice->sample.looping_mode == SS_LOOP_LOOP_RELEASE ||
		                            voice->sample.looping_mode == SS_LOOP_ALTERNATING);
		voice->sample.has_looped = false;

		voice->note_id = note_id;

		/* Apply portamento */
		voice->portamento_duration = porta_time;
		voice->portamento_from_key = porta_from_key;

		/* Handle exclusive class: cut other voices in same class.
		 * Upstream applies this before the note's own voices exist, so the
		 * own_voices_start boundary keeps a stereo pair (e.g. hard-panned
		 * L/R drum samples sharing one class) from cutting itself. A same-
		 * class voice whose start_time is still in the future (delayVoice)
		 * never sounds upstream: retire it instead of releasing it. */
		if(voice->exclusive_class > 0) {
			for(size_t vi = 0; vi < own_voices_start; vi++) {
				SS_Voice *ov = ch->voices[vi];
				if(ov->is_active &&
				   ov->exclusive_class == voice->exclusive_class) {
					if(ov->start_time > time) ov->is_active = false;
					else ss_voice_exclusive_release(ov, time);
				}
			}
		}

		/* Enforce the global voice cap before the new voice joins. */
		if(proc) enforce_voice_cap(proc, time, ch, own_voices_start);

		channel_add_voice(ch, voice);
		if(proc) proc->voice_count++;
	}

	if(!sd_cached) ss_synthesis_data_free_array(synth_data, sd_count);
	ss_channel_remove_finished_voices(ch);
}
