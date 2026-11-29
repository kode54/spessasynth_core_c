/**
 * processor.c
 * Core synthesis engine — SS_Processor.
 * Port of processor.ts.
 */

#define _USE_MATH_DEFINES
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if __has_include(<spessasynth_core/spessasynth.h>)
#include <spessasynth_core/midi_enums.h>
#include <spessasynth_core/synth.h>
#include <spessasynth_core/random.h>
#else
#include "spessasynth/midi/midi_enums.h"
#include "spessasynth/synthesizer/synth.h"
#include "spessasynth/utils/random.h"
#endif

/* 1 / cos(pi/4)^2 = 2.0: corrects insertion send levels from 0-1 to 0-2 range */
extern void ss_sinc_table_init(void);

#define EFX_SENDS_GAIN_CORRECTION 2.0

/* Smoothing factors tuned at 44 100 Hz, scaled linearly to target rate */
#define VOLENV_SMOOTHING_44K 0.01
#define PAN_SMOOTHING_44K 0.05
#define FILTER_SMOOTHING_44K 0.03

extern void ss_channel_compute_modulators(SS_MIDIChannel *ch, double time);
extern void ss_channel_compute_modulators_for(SS_MIDIChannel *ch, double time,
                                              int source_uses_cc, int source_index);
extern void ss_voice_compute_modulators(SS_Voice *v, const SS_MIDIChannel *ch, double time);
extern void ss_voice_compute_modulators_for(SS_Voice *v, const SS_MIDIChannel *ch,
                                            double time, int source_uses_cc, int source_index);
extern void ss_channel_set_tuning(SS_MIDIChannel *ch, double cents);
extern void ss_channel_set_custom_controller(SS_MIDIChannel *ch, SS_CustomController type, double val);
extern void ss_processor_init_parameters(SS_Processor *proc);

void ss_processor_set_midi_volume(SS_Processor *proc, double volume);

/* ── Helpers ─────────────────────────────────────────────────────────────── */

/* Build a flat pointer array of every SS_FilteredBank currently
 * registered, in search order.  Caller must free() *out_fbanks. */
static size_t proc_collect_fbanks(SS_Processor *proc, SS_FilteredBank ***out_fbanks) {
	size_t total = 0;
	for(size_t g = 0; g < proc->bank_group_count; g++) {
		SS_FilteredBanks *fbs = proc->bank_groups[g].banks;
		if(fbs) total += fbs->count;
	}
	if(total == 0) {
		*out_fbanks = NULL;
		return 0;
	}
	SS_FilteredBank **arr = (SS_FilteredBank **)malloc(total * sizeof(*arr));
	if(!arr) {
		*out_fbanks = NULL;
		return 0;
	}
	size_t idx = 0;
	for(size_t g = 0; g < proc->bank_group_count; g++) {
		SS_FilteredBanks *fbs = proc->bank_groups[g].banks;
		if(!fbs) continue;
		for(size_t i = 0; i < fbs->count; i++)
			arr[idx++] = &fbs->fbanks[i];
	}
	*out_fbanks = arr;
	return total;
}

/* Upstream's SoundBankManager.getPreset.  Beyond the bank lookup, a GS/GM drum
 * request gets a user drum kit preset when the stack does not answer it with a
 * drum preset at that same program: the kits exist in every map but the SC-55
 * one (bank LSB 1), drum parts ignore bank MSB, and XG never sees them.  A bank
 * kit at the same program hides them. */
static SS_BasicPreset *proc_select_preset(SS_Processor *proc,
                                          SS_FilteredBank **arr, size_t total,
                                          int target_channel,
                                          uint8_t program,
                                          uint16_t bank_msb, uint16_t bank_lsb,
                                          bool is_drum) {
	SS_BasicPreset *p = ss_filtered_banks_find_preset(arr, total, target_channel,
	                                                  program, bank_msb, bank_lsb,
	                                                  (int)proc->midi_params.system,
	                                                  is_drum);
	if(total == 0 || ss_midi_system_is_xg_family(proc->midi_params.system) ||
	   !is_drum || bank_lsb == 1 ||
	   (p && p->is_gm_gs_drum && p->program == program))
		return p;
	if(program == SS_GS_USER_DRUM_1) return &proc->user_drum_presets[0];
	if(program == SS_GS_USER_DRUM_2) return &proc->user_drum_presets[1];
	return p;
}

SS_BasicPreset *ss_processor_resolve_preset(SS_Processor *proc,
                                            int target_channel,
                                            uint8_t program,
                                            uint16_t bank_msb,
                                            uint16_t bank_lsb,
                                            bool is_drum) {
	SS_FilteredBank **arr = NULL;
	size_t total = proc_collect_fbanks(proc, &arr);
	SS_BasicPreset *p = proc_select_preset(proc, arr, total, target_channel,
	                                       program, bank_msb, bank_lsb, is_drum);
	free(arr);
	return p;
}

/* Drop cached user-kit voice data for one kit (kit < 0: all kits).  Called
 * where upstream clears its voice cache: bank list changes, and a user kit
 * being committed at program change. */
void ss_processor_purge_user_drum_cache(SS_Processor *proc, int kit) {
	int lo = kit < 0 ? 0 : kit;
	int hi = kit < 0 ? SS_USER_DRUM_SET_COUNT : kit + 1;
	if(lo < 0) lo = 0;
	if(hi > SS_USER_DRUM_SET_COUNT) hi = SS_USER_DRUM_SET_COUNT;
	for(int k = lo; k < hi; k++) {
		for(int n = 0; n < 128; n++) {
			for(int v = 0; v < 128; v++) {
				SS_SynthesisData **slot = &proc->user_drum_voice_cache[k][n][v];
				if(*slot) {
					ss_synthesis_data_free_array(*slot, proc->user_drum_voice_cache_count[k][n][v]);
					*slot = NULL;
				}
			}
		}
	}
}

/** Re-resolve preset for every channel after a soundbank or system change. */
static void proc_refresh_presets(SS_Processor *proc) {
	/* Upstream's updatePresetList clears the voice cache before re-pointing
	 * the channels at the new preset objects. */
	ss_processor_purge_user_drum_cache(proc, -1);
	SS_FilteredBank **arr = NULL;
	size_t total = proc_collect_fbanks(proc, &arr);
	for(int i = 0; i < proc->channel_count; i++) {
		SS_MIDIChannel *ch = proc->midi_channels[i];
		if(!ch) continue;
		SS_BasicPreset *p = proc_select_preset(proc, arr, total, ch->channel_number,
		                                       ch->program, ch->bank_msb,
		                                       ch->bank_lsb,
		                                       ch->patch_is_gm_gs_drum);
		if(p) ch->preset = p;
	}
	free(arr);
}

/* ── Create / free ───────────────────────────────────────────────────────── */

SS_Processor *ss_processor_create(uint32_t sample_rate,
                                  const SS_ProcessorOptions *opts) {
	SS_Processor *proc = (SS_Processor *)calloc(1, sizeof(SS_Processor));
	if(!proc) return NULL;

	proc->sample_rate = sample_rate;

	if(opts) {
		proc->options = *opts;
	} else {
		proc->options.enable_effects = true;
		proc->options.voice_cap = 512;
		proc->options.interpolation = SS_INTERP_HERMITE;
		proc->options.preload_all_samples = false;
		proc->options.preload_instruments = true;
	}

	/* System and MIDI parameter defaults */
	ss_processor_init_parameters(proc);

	for(int i = 0; i < SS_USER_DRUM_SET_COUNT; i++) {
		ss_user_drum_set_reset(&proc->user_drum_sets[i]);
		/* The kits are zoneless presets, as upstream's UserDrumSet is: a GS/GM
		 * drum request at 64/65 that no bank answers at that same program
		 * resolves to one of these, and note-on sounds each key's binding. */
		SS_BasicPreset *p = &proc->user_drum_presets[i];
		snprintf(p->name, sizeof(p->name), "User Drum Set %d", i + 1);
		p->program = (uint8_t)(SS_GS_USER_DRUM_1 + i);
		p->bank_msb = 0;
		p->bank_lsb = 0;
		p->is_gm_gs_drum = true;
	}

	/* MIDI volume */
	ss_processor_set_midi_volume(proc, 1.0);
	proc->pan_left = proc->pan_right = cos(M_PI / 4.0); /* Center */

	/* Smoothing factors — scale relative to 44 100 Hz reference */
	proc->sample_time = 1.0 / (double)sample_rate;
	const double sr_scale = 44100.0 / (double)sample_rate;
	proc->volume_envelope_smoothing_factor = VOLENV_SMOOTHING_44K * sr_scale;
	proc->filter_smoothing_factor = FILTER_SMOOTHING_44K * sr_scale;
	proc->pan_smoothing_factor = PAN_SMOOTHING_44K * sr_scale;

	/* Create 16 MIDI channels for each of the SS_MIDI_PORT_COUNT ports */
	for(int i = 0; i < SS_CHANNEL_COUNT * SS_MIDI_PORT_COUNT; i++) {
		SS_MIDIChannel *ch = ss_channel_new(i, proc);
		if(!ch) {
			ss_processor_free(proc);
			return NULL;
		}
		proc->midi_channels[i] = ch;
		proc->channel_count++;
	}

	proc->reverb = ss_reverb_create((double)sample_rate, SS_MAX_SOUND_CHUNK);
	proc->chorus = ss_chorus_create((double)sample_rate, SS_MAX_SOUND_CHUNK);
	proc->delay = ss_delay_create((double)sample_rate, SS_MAX_SOUND_CHUNK);
	proc->equalizer = ss_gs_equalizer_create(sample_rate);
	if(!proc->reverb || !proc->chorus || !proc->delay || !proc->equalizer) {
		ss_processor_free(proc);
		return NULL;
	}

	/* XG stereo effect blocks. The DSP type maps land with the XG DSP port;
	 * for now each block falls back to Thru. */
	proc->xg_reverb = ss_xg_reverb_block_new((double)sample_rate, SS_MAX_SOUND_CHUNK);
	proc->xg_chorus = ss_xg_chorus_block_new((double)sample_rate, SS_MAX_SOUND_CHUNK);
	proc->xg_variation = ss_xg_variation_block_new((double)sample_rate, SS_MAX_SOUND_CHUNK);
	for(int i = 0; i < SS_XG_INSERTION_COUNT; i++) {
		proc->xg_insertion[i] = ss_xg_insertion_block_new((double)sample_rate, SS_MAX_SOUND_CHUNK);
		proc->xg_insertion[i]->part_number = 127;
	}

	/* Build the sinc kernel table once, before any voice can ask for it. */
	ss_sinc_table_init();

	proc->random_state = SS_RANDOM_DEFAULT_SEED;

	ss_processor_system_reset(proc);

	return proc;
}

/* Defined with the message queue, below the dispatch entry points it calls. */
static void drain_event_queue(SS_Processor *proc);
/* Defined with the other GS EFX control-source helpers, further down. */
static void ss_processor_efx_control(SS_Processor *proc, int ch, int source, int value);

void ss_processor_free(SS_Processor *proc) {
	if(!proc) return;

	for(int i = 0; i < proc->channel_count; i++) {
		ss_channel_free(proc->midi_channels[i]);
		proc->midi_channels[i] = NULL;
	}

	for(size_t i = 0; i < proc->event_queue_count; i++)
		free(proc->event_queue[i].data);
	free(proc->event_queue);
	proc->event_queue = NULL;
	proc->event_queue_count = 0;
	proc->event_queue_allocated = 0;

	/* Channels retire their voices into the pool; free it once they're gone. */
	ss_voice_pool_free(&proc->voice_pool);

	/* Cached user-kit voice data references samples owned by the banks. */
	ss_processor_purge_user_drum_cache(proc, -1);

	for(size_t i = 0; i < proc->bank_group_count; i++) {
		SS_ProcessorBankGroup *g = &proc->bank_groups[i];
		ss_filtered_banks_free(g->banks, !g->external_banks);
		free(g->id);
	}
	free(proc->bank_groups);

	/* Free MTS tuning grid if allocated */
	if(proc->tunings) {
		for(int i = 0; i < 128; i++) free(proc->tunings[i]);
		free(proc->tunings);
	}

	ss_reverb_free(proc->reverb);
	ss_chorus_free(proc->chorus);
	ss_delay_free(proc->delay);
	ss_gs_equalizer_free(proc->equalizer);
	ss_insertion_free(proc->insertion);

	ss_xg_block_destroy(proc->xg_reverb);
	ss_xg_block_destroy(proc->xg_chorus);
	ss_xg_block_destroy(proc->xg_variation);
	for(int i = 0; i < SS_XG_INSERTION_COUNT; i++)
		ss_xg_block_destroy(proc->xg_insertion[i]);

	free(proc);
}

/* ── Soundbank management ────────────────────────────────────────────────── */

SS_SoundBank *ss_processor_get_soundbank(SS_Processor *proc, const char *id) {
	for(size_t i = 0; i < proc->bank_group_count; i++) {
		if(strcmp(proc->bank_groups[i].id, id) == 0) {
			SS_FilteredBanks *fbs = proc->bank_groups[i].banks;
			if(fbs && fbs->count > 0) return fbs->fbanks[0].parent_bank;
			return NULL;
		}
	}
	return NULL;
}

/* Grow the bank_groups array by one slot and return the index of the
 * newly inserted entry (at `insert_at_head ? 0 : count`).  Returns -1
 * on OOM. */
static int proc_bank_group_reserve(SS_Processor *proc, bool insert_at_head) {
	if(proc->bank_group_count >= proc->bank_group_allocated) {
		const size_t existing = proc->bank_group_allocated;
		const size_t new_allocated = existing ? existing * 2 : 4;
		SS_ProcessorBankGroup *next = (SS_ProcessorBankGroup *)realloc(
		proc->bank_groups, new_allocated * sizeof(*next));
		if(!next) return -1;
		memset(next + existing, 0, (new_allocated - existing) * sizeof(*next));
		proc->bank_groups = next;
		proc->bank_group_allocated = new_allocated;
	}
	if(insert_at_head && proc->bank_group_count > 0) {
		for(size_t i = proc->bank_group_count; i > 0; i--)
			proc->bank_groups[i] = proc->bank_groups[i - 1];
		proc->bank_group_count++;
		return 0;
	}
	return (int)(proc->bank_group_count++);
}

/* Locate an existing group by id; returns index or -1. */
static int proc_bank_group_find(SS_Processor *proc, const char *id) {
	for(size_t i = 0; i < proc->bank_group_count; i++) {
		if(strcmp(proc->bank_groups[i].id, id) == 0) return (int)i;
	}
	return -1;
}

/* Internal: install a pre-built SS_FilteredBanks under an id.  On
 * replacement, the previous group's banks are freed respecting the
 * previous group's external_banks flag. */
static bool proc_install_group(SS_Processor *proc, SS_FilteredBanks *banks,
                               const char *id, bool insert, bool external_banks) {
	int existing = proc_bank_group_find(proc, id);
	if(existing >= 0) {
		SS_ProcessorBankGroup *g = &proc->bank_groups[existing];
		ss_filtered_banks_free(g->banks, !g->external_banks);
		g->banks = banks;
		g->external_banks = external_banks;
		proc_refresh_presets(proc);
		return true;
	}

	int idx = proc_bank_group_reserve(proc, insert);
	if(idx < 0) return false;

	SS_ProcessorBankGroup *g = &proc->bank_groups[idx];
	size_t len = strlen(id);
	g->id = (char *)malloc(len + 1);
	if(!g->id) {
		/* Roll back the reservation. */
		if(insert) {
			for(size_t i = 0; i + 1 < proc->bank_group_count; i++)
				proc->bank_groups[i] = proc->bank_groups[i + 1];
		}
		proc->bank_group_count--;
		return false;
	}
	memcpy(g->id, id, len);
	g->id[len] = '\0';
	g->banks = banks;
	g->external_banks = external_banks;

	proc_refresh_presets(proc);
	return true;
}

/* Walk every instrument zone reachable from the filtered banks' parent
 * banks and eagerly decode its per-zone sample, so the audio thread
 * never triggers a Vorbis/FLAC decode.  Parent banks are deduplicated
 * so a bank shared by multiple fbanks is only walked once.  Individual
 * decode failures are ignored — the bank is still considered loaded. */
static void preload_filtered_banks_samples(SS_FilteredBanks *fbs) {
	if(!fbs || fbs->count == 0) return;

	SS_SoundBank **seen = (SS_SoundBank **)malloc(fbs->count * sizeof(*seen));
	if(!seen) return;
	size_t seen_count = 0;

	for(size_t i = 0; i < fbs->count; i++) {
		SS_SoundBank *bank = fbs->fbanks[i].parent_bank;
		if(!bank) continue;
		bool already = false;
		for(size_t j = 0; j < seen_count; j++) {
			if(seen[j] == bank) {
				already = true;
				break;
			}
		}
		if(already) continue;
		seen[seen_count++] = bank;

		for(size_t ii = 0; ii < bank->instrument_count; ii++) {
			SS_BasicInstrument *inst = &bank->instruments[ii];
			for(size_t zi = 0; zi < inst->zone_count; zi++) {
				SS_BasicSample *s = inst->zones[zi].sample;
				if(s) ss_sample_decode(s);
			}
		}
	}

	free(seen);
}

bool ss_processor_load_soundbank(SS_Processor *proc,
                                 SS_SoundBank *bank, const char *id, int offset,
                                 bool insert) {
	if(!proc || !bank || !id) return false;

	int clamped_offset = (offset >= 0 && offset <= 65535) ? offset : 0;
	SS_FilteredBankRule rule = {
		.source_program = -1,
		.source_bank = -1,
		.destination_program = 0,
		.destination_bank = clamped_offset,
		.minimum_channel = 0,
		.channel_count = 0
	};
	SS_FilteredBanks *fbs = ss_filtered_banks_build(bank, &rule, 1);
	if(!fbs) return false;

	if(!proc_install_group(proc, fbs, id, insert, /*external_banks=*/false)) {
		/* Install failed — caller retains bank ownership (consistent with
		 * the prior API contract), so free only the filtered-preset
		 * shell, not the underlying SS_SoundBank. */
		ss_filtered_banks_free(fbs, /*free_banks=*/false);
		return false;
	}
	if(proc->options.preload_all_samples)
		preload_filtered_banks_samples(fbs);
	return true;
}

bool ss_processor_load_filtered_banks(SS_Processor *proc,
                                      SS_FilteredBanks *banks, const char *id,
                                      bool insert) {
	if(!proc || !banks || !id) return false;
	if(!proc_install_group(proc, banks, id, insert, /*external_banks=*/false))
		return false;
	if(proc->options.preload_all_samples)
		preload_filtered_banks_samples(banks);
	return true;
}

bool ss_processor_remove_soundbank(SS_Processor *proc, const char *id, bool dontfree) {
	int idx = proc_bank_group_find(proc, id);
	if(idx < 0) return false;

	SS_ProcessorBankGroup *g = &proc->bank_groups[idx];
	ss_filtered_banks_free(g->banks, !dontfree && !g->external_banks);
	free(g->id);

	size_t last = proc->bank_group_count - 1;
	if((size_t)idx != last) {
		for(size_t ii = (size_t)idx + 1; ii <= last; ii++)
			proc->bank_groups[ii - 1] = proc->bank_groups[ii];
	}
	memset(&proc->bank_groups[last], 0, sizeof(proc->bank_groups[last]));
	proc->bank_group_count--;
	proc_refresh_presets(proc);
	return true;
}

/* ── Event callback ──────────────────────────────────────────────────────── */

void ss_processor_set_event_callback(SS_Processor *proc,
                                     SS_EventCallback cb, void *userdata) {
	proc->event_callback = cb;
	proc->event_userdata = userdata;
}

void ss_processor_event_emit(SS_Processor *proc, SS_SynthEventType type,
                             int channel, int v1, int v2) {
	if(!proc->event_callback || !proc->system_params.events_enabled) return;
	SS_SynthEvent ev;
	ev.type = type;
	ev.channel = channel;
	ev.value1 = v1;
	ev.value2 = v2;
	proc->event_callback(&ev, proc->event_userdata);
}

/* ── Render ──────────────────────────────────────────────────────────────── */

static void ss_processor_render_internal(SS_Processor *proc,
                                         float *out_left, float *out_right,
                                         double *reverb,
                                         double *chorus,
                                         double *delay,
                                         uint32_t sample_count) {
	if(!proc || sample_count == 0) return;

	/* Use silent scratch buffers when caller passes NULL for effects */
	double *rvb = reverb;
	double *chr = chorus;
	double *dly = delay;

	/* Queued messages are applied against the clock of the block about to be
	 * rendered, matching upstream, which drains its queue at the top of
	 * renderAudio before any voice is touched. */
	drain_event_queue(proc);

	proc->voice_count = 0;

	double time_now = proc->current_time;

	for(int i = 0; i < proc->channel_count; i++) {
		SS_MIDIChannel *ch = proc->midi_channels[i];
		if(!ch || ch->system_params.is_muted || ch->voice_count == 0) continue;

		if(proc->system_params.effects_enabled && ch->midi_params.efx_assign &&
		   proc->insertion_active) {
			/* Route this channel's mix bus into the insertion input buffers.
			 * The per-group effect sends still go to the system effect inputs:
			 * upstream's mixVoiceSendBuffer adds them unconditionally; the EFX
			 * unit's own wet sends (insertion process) are a separate, additive
			 * contribution. */
			ss_channel_render(ch, time_now, rvb, chr, dly, sample_count);
			for(uint32_t j = 0; j < sample_count; j++) {
				proc->insertion_left[j] = (float)((double)proc->insertion_left[j] + ch->output_left[j]);
				proc->insertion_right[j] = (float)((double)proc->insertion_right[j] + ch->output_right[j]);
			}
		} else if(proc->system_params.effects_enabled && ch->midi_params.eq_enabled) {
			/* GS equalizer on for this part (the tone-map 0x20 switch): its
			 * output goes into the equalizer input instead of the stereo
			 * output; the sends still go out per voice as usual. */
			ss_channel_render(ch, time_now, rvb, chr, dly, sample_count);
			for(uint32_t j = 0; j < sample_count; j++) {
				proc->equalizer_left[j] = (float)((double)proc->equalizer_left[j] + ch->output_left[j]);
				proc->equalizer_right[j] = (float)((double)proc->equalizer_right[j] + ch->output_right[j]);
			}
		} else {
			ss_channel_render(ch, time_now, rvb, chr, dly, sample_count);
			/* Upstream's "Mix channel data": one float32 rounding per write. */
			for(uint32_t j = 0; j < sample_count; j++) {
				out_left[j] = (float)((double)out_left[j] + ch->output_left[j]);
				out_right[j] = (float)((double)out_right[j] + ch->output_right[j]);
			}
		}

		proc->voice_count += (int)ch->voice_count;
	}

	/* Advance time */
	proc->current_time += (double)sample_count * proc->sample_time;
}

/* Mix a system effect's wet output into the stereo output with return gain
 * and equal-power pan (upstream system_effect.ts mixSystemEffect). */
static void xg_mix_system(SS_XGEffectBlock *b, float *out_left, float *out_right,
                          int start, int n) {
	const double gain = b->return_level / 64.0;
	int pan = b->pan;
	if(pan < 1) pan = 1;
	if(pan > 127) pan = 127;
	const double real = (pan - 1) / 126.0;
	const double gl = cos((M_PI / 2) * real) * gain;
	const double gr = sin((M_PI / 2) * real) * gain;
	for(int i = 0; i < n; i++) {
		out_left[start + i] = (float)((double)out_left[start + i] + (double)b->output_left[i] * gl);
		out_right[start + i] = (float)((double)out_right[start + i] + (double)b->output_right[i] * gr);
	}
}

/* Insertion-assigned parts route their reverb/chorus sends globally from the
 * processed output (raw CC91/CC93), not per-voice in renderVoice. */
static void xg_route_insertion_sends(SS_Processor *proc, const SS_MIDIChannel *ch,
                                     const float *wet_l, const float *wet_r, int n) {
	const double rev_send = proc->system_params.reverb_gain *
		((ch->midi_controllers[SS_MIDCON_REVERB_DEPTH] >> 7) / 127.0);
	const double cho_send = proc->system_params.chorus_gain *
		((ch->midi_controllers[SS_MIDCON_CHORUS_DEPTH] >> 7) / 127.0);
	if(rev_send <= 0 && cho_send <= 0) return;
	for(int i = 0; i < n; i++) {
		if(rev_send > 0) {
			proc->xg_reverb_input_l[i] = (float)((double)proc->xg_reverb_input_l[i] + (double)wet_l[i] * rev_send);
			proc->xg_reverb_input_r[i] = (float)((double)proc->xg_reverb_input_r[i] + (double)wet_r[i] * rev_send);
		}
		if(cho_send > 0) {
			proc->xg_chorus_input_l[i] = (float)((double)proc->xg_chorus_input_l[i] + (double)wet_l[i] * cho_send);
			proc->xg_chorus_input_r[i] = (float)((double)proc->xg_chorus_input_r[i] + (double)wet_r[i] * cho_send);
		}
	}
}

/* The XG render path: stereo sends, per-part insertion units, variation
 * (insertion or system), dry level, then variation->chorus->reverb. */
static void ss_processor_render_xg(SS_Processor *proc,
                                   float *out_left, float *out_right,
                                   uint32_t sample_count) {
	const int n = (int)sample_count;
	memset(proc->xg_reverb_send_l, 0, sizeof(double) * n);
	memset(proc->xg_reverb_send_r, 0, sizeof(double) * n);
	memset(proc->xg_chorus_send_l, 0, sizeof(double) * n);
	memset(proc->xg_chorus_send_r, 0, sizeof(double) * n);
	memset(proc->xg_variation_send_l, 0, sizeof(double) * n);
	memset(proc->xg_variation_send_r, 0, sizeof(double) * n);

	const double time_now = proc->current_time;
	const bool fx = proc->system_params.effects_enabled;

	/* Cache insertion assignment so renderVoice bypasses the per-voice sends
	 * for these parts (their sends are routed globally below). */
	if(fx) {
		for(int i = 0; i < proc->channel_count; i++) {
			SS_MIDIChannel *ch = proc->midi_channels[i];
			if(ch) {
				ch->midi_params.xg_insertion_assigned = false;
				ch->midi_params.xg_insertion_number = -1;
			}
		}
		for(int u = 0; u < SS_XG_INSERTION_COUNT; u++) {
			int part = proc->xg_insertion[u]->part_number;
			if(part >= 0 && part < proc->channel_count && proc->midi_channels[part]) {
				proc->midi_channels[part]->midi_params.xg_insertion_assigned = true;
				proc->midi_channels[part]->midi_params.xg_insertion_number = u;
			}
		}
		if(proc->xg_variation_insertion) {
			int part = proc->xg_variation->part_number;
			if(part >= 0 && part < proc->channel_count && proc->midi_channels[part])
				proc->midi_channels[part]->midi_params.xg_insertion_assigned = true;
		}
	}

	/* Render voices. Everything lands on the channel's float64 mix bus first;
	 * insertion-assigned parts are deferred below (their block runs on the bus
	 * in place after the sends move, like upstream's processXGInsertion), the
	 * rest mix into the output through the channel-mix path, scaled by the dry
	 * level when variation is system, while the voice renderer accumulates the
	 * stereo XG sends in double. */
	for(int i = 0; i < proc->channel_count; i++) {
		SS_MIDIChannel *ch = proc->midi_channels[i];
		if(!ch) continue;
		/* The variation insertion part is rendered once below (its output is
		 * replaced by the effect), not mixed dry here. */
		if(fx && proc->xg_variation_insertion && i == proc->xg_variation->part_number)
			continue;

		/* Upstream runs processXGInsertion every quantum regardless of voice
		 * state (synthesizer/processor.ts): a silent part still feeds zeros,
		 * keeping the effect's phase, fade state and feedback tails alive. */
		if(fx && ch->midi_params.xg_insertion_assigned &&
		   ch->midi_params.xg_insertion_number >= 0 &&
		   ch->midi_params.xg_insertion_number < SS_XG_INSERTION_COUNT) {
			ss_channel_render(ch, time_now, NULL, NULL, NULL, sample_count);
		} else {
			if(ch->system_params.is_muted || ch->voice_count == 0) continue;
			ss_channel_render(ch, time_now, NULL, NULL, NULL, sample_count);
			const double gain = (fx && !proc->xg_variation_insertion)
				? ch->midi_params.dry_level / 127.0 : 1.0;
			for(int j = 0; j < n; j++) {
				out_left[j] = (float)((double)out_left[j] + (double)ch->output_left[j] * gain);
				out_right[j] = (float)((double)out_right[j] + (double)ch->output_right[j] * gain);
			}
		}
		proc->voice_count += (int)ch->voice_count;
	}

	/* Move the voice sends into the float32 effect inputs (upstream moveSends).
	 * Upstream runs this even with effects off, and so do we. */
	for(int j = 0; j < n; j++) {
		proc->xg_reverb_input_l[j] = (float)proc->xg_reverb_send_l[j];
		proc->xg_reverb_send_l[j] = 0.0;
		proc->xg_reverb_input_r[j] = (float)proc->xg_reverb_send_r[j];
		proc->xg_reverb_send_r[j] = 0.0;
		proc->xg_chorus_input_l[j] = (float)proc->xg_chorus_send_l[j];
		proc->xg_chorus_send_l[j] = 0.0;
		proc->xg_chorus_input_r[j] = (float)proc->xg_chorus_send_r[j];
		proc->xg_chorus_send_r[j] = 0.0;
		proc->xg_variation_input_l[j] = (float)proc->xg_variation_send_l[j];
		proc->xg_variation_send_l[j] = 0.0;
		proc->xg_variation_input_r[j] = (float)proc->xg_variation_send_r[j];
		proc->xg_variation_send_r[j] = 0.0;
	}

	if(!fx) return;

	/* Insertion-assigned parts: the block processes the bus in place (the
	 * double bus crosses to the float32 input with a single rounding), the
	 * processed output mixes to the output through the channel-mix path,
	 * which applies the XG dry level (upstream "Mix channel data" dryLevel
	 * branch), and the sends use the unscaled wet, matching upstream. */
	for(int i = 0; i < proc->channel_count; i++) {
		SS_MIDIChannel *ch = proc->midi_channels[i];
		if(!ch) continue;
		if(proc->xg_variation_insertion && i == proc->xg_variation->part_number)
			continue;
		if(!(ch->midi_params.xg_insertion_assigned &&
		     ch->midi_params.xg_insertion_number >= 0 &&
		     ch->midi_params.xg_insertion_number < SS_XG_INSERTION_COUNT))
			continue;
		SS_XGEffectBlock *ins = proc->xg_insertion[ch->midi_params.xg_insertion_number];
		for(int j = 0; j < n; j++) {
			proc->insertion_left[j] = (float)ch->output_left[j];
			proc->insertion_right[j] = (float)ch->output_right[j];
		}
		if(ins->processor)
			ins->processor->process(ins->processor, proc->insertion_left, proc->insertion_right,
			                        ins->output_left, ins->output_right, n, true);
		const double gain = proc->xg_variation_insertion
		                    ? 1.0 : ch->midi_params.dry_level / 127.0;
		for(int j = 0; j < n; j++) {
			out_left[j] = (float)((double)out_left[j] + (double)ins->output_left[j] * gain);
			out_right[j] = (float)((double)out_right[j] + (double)ins->output_right[j] * gain);
		}
		xg_route_insertion_sends(proc, ch, ins->output_left, ins->output_right, n);
	}

	/* Variation in insertion mode is processed last as an insertion. */
	if(proc->xg_variation_insertion) {
		SS_XGEffectBlock *v = proc->xg_variation;
		int part = v->part_number;
		if(part >= 0 && part < proc->channel_count && proc->midi_channels[part]) {
			SS_MIDIChannel *pch = proc->midi_channels[part];
			ss_channel_render(pch, time_now, NULL, NULL, NULL, sample_count);
			for(int j = 0; j < n; j++) {
				proc->insertion_left[j] = (float)pch->output_left[j];
				proc->insertion_right[j] = (float)pch->output_right[j];
			}
			if(v->processor)
				v->processor->process(v->processor, proc->insertion_left, proc->insertion_right,
				                      v->output_left, v->output_right, n, true);
			for(int j = 0; j < n; j++) {
				out_left[j] = (float)((double)out_left[j] + (double)v->output_left[j]);
				out_right[j] = (float)((double)out_right[j] + (double)v->output_right[j]);
			}
			xg_route_insertion_sends(proc, proc->midi_channels[part], v->output_left, v->output_right, n);
		}
	} else {
		/* Variation system feeds chorus and reverb, gated by its send levels
		 * (gain send/64), independent of the return. */
		SS_XGEffectBlock *v = proc->xg_variation;
		if(v->processor)
			v->processor->process(v->processor, proc->xg_variation_input_l, proc->xg_variation_input_r,
			                      v->output_left, v->output_right, n, false);
		xg_mix_system(v, out_left, out_right, 0, n);
		if(v->send_to_reverb > 0) {
			const double g = v->send_to_reverb / 64.0;
			for(int j = 0; j < n; j++) {
				proc->xg_reverb_input_l[j] = (float)((double)proc->xg_reverb_input_l[j] + (double)v->output_left[j] * g);
				proc->xg_reverb_input_r[j] = (float)((double)proc->xg_reverb_input_r[j] + (double)v->output_right[j] * g);
			}
		}
		if(v->send_to_chorus > 0) {
			const double g = v->send_to_chorus / 64.0;
			for(int j = 0; j < n; j++) {
				proc->xg_chorus_input_l[j] = (float)((double)proc->xg_chorus_input_l[j] + (double)v->output_left[j] * g);
				proc->xg_chorus_input_r[j] = (float)((double)proc->xg_chorus_input_r[j] + (double)v->output_right[j] * g);
			}
		}
	}

	/* Chorus feeds reverb, gated by its send level (gain send/64). */
	SS_XGEffectBlock *c = proc->xg_chorus;
	if(c->processor)
		c->processor->process(c->processor, proc->xg_chorus_input_l, proc->xg_chorus_input_r,
		                      c->output_left, c->output_right, n, false);
	xg_mix_system(c, out_left, out_right, 0, n);
	if(c->send_to_reverb != 0) {
		const double g = c->send_to_reverb / 64.0;
		for(int j = 0; j < n; j++) {
			proc->xg_reverb_input_l[j] = (float)((double)proc->xg_reverb_input_l[j] + (double)c->output_left[j] * g);
			proc->xg_reverb_input_r[j] = (float)((double)proc->xg_reverb_input_r[j] + (double)c->output_right[j] * g);
		}
	}

	/* Reverb last, straight to output. */
	SS_XGEffectBlock *r = proc->xg_reverb;
	if(r->processor)
		r->processor->process(r->processor, proc->xg_reverb_input_l, proc->xg_reverb_input_r,
		                      r->output_left, r->output_right, n, false);
	xg_mix_system(r, out_left, out_right, 0, n);
}

void ss_processor_render(SS_Processor *proc,
                         float *out_left, float *out_right,
                         uint32_t sample_count) {
	if(!proc || sample_count == 0) return;

	memset(out_left, 0, sizeof(float) * sample_count);
	memset(out_right, 0, sizeof(float) * sample_count);

	/* XG uses its own stereo effect chain. */
	if(proc->midi_params.system == SS_SYSTEM_XG) {
		while(sample_count) {
			const int block_count = sample_count > SS_MAX_SOUND_CHUNK ? SS_MAX_SOUND_CHUNK : sample_count;
			sample_count -= block_count;
			drain_event_queue(proc);
			proc->voice_count = 0;
			ss_processor_render_xg(proc, out_left, out_right, block_count);
			proc->current_time += (double)block_count * proc->sample_time;
			out_left += block_count;
			out_right += block_count;
		}
		return;
	}

	float *reverb;
	float *chorus;
	float *delay;

	reverb = proc->reverb_buffer;
	chorus = proc->chorus_buffer;
	delay = proc->delay_buffer;

	while(sample_count) {
		const int block_count = sample_count > SS_MAX_SOUND_CHUNK ? SS_MAX_SOUND_CHUNK : sample_count;
		sample_count -= block_count;

		memset(proc->gs_reverb_send, 0, sizeof(double) * block_count);
		memset(proc->gs_chorus_send, 0, sizeof(double) * block_count);
		/* Cleared even when the delay looks idle: a voice's own variation send
		 * arms delay_active during the render below, and upstream (which moves
		 * the sends after rendering) never mixes a stale block into it. */
		memset(proc->gs_delay_send, 0, sizeof(double) * block_count);
		if(proc->system_params.effects_enabled && proc->insertion_active) {
			memset(proc->insertion_left, 0, sizeof(float) * block_count);
			memset(proc->insertion_right, 0, sizeof(float) * block_count);
		}
		if(proc->system_params.effects_enabled) {
			memset(proc->equalizer_left, 0, sizeof(float) * block_count);
			memset(proc->equalizer_right, 0, sizeof(float) * block_count);
		}

		ss_processor_render_internal(proc, out_left, out_right,
		                             proc->gs_reverb_send, proc->gs_chorus_send, proc->gs_delay_send,
		                             block_count);

		/* Upstream's moveSends: the float64 voice sends cross to the float32
		 * effect inputs with exactly one rounding per sample. */
		for(int j = 0; j < block_count; j++) {
			reverb[j] = (float)proc->gs_reverb_send[j];
			proc->gs_reverb_send[j] = 0.0;
			chorus[j] = (float)proc->gs_chorus_send[j];
			proc->gs_chorus_send[j] = 0.0;
			delay[j] = (float)proc->gs_delay_send[j];
			proc->gs_delay_send[j] = 0.0;
		}

		/* Run insertion processor first: it feeds into the stereo out and effect buses */
		if(proc->system_params.effects_enabled && proc->insertion_active && proc->insertion) {
			/* Upstream's sendEQSwitch: with it on (the default) the EFX output
			 * lands in the equalizer input, and the equalizer then puts it on
			 * the stereo output a stage later. The out pointers are already
			 * block-advanced here, so the start index is 0 either way. */
			const bool to_equalizer = proc->insertion->send_eq_switch;
			proc->insertion->process(proc->insertion,
			                         proc->insertion_left, proc->insertion_right,
			                         to_equalizer ? proc->equalizer_left : out_left,
			                         to_equalizer ? proc->equalizer_right : out_right,
			                         reverb, chorus, delay,
			                         0, block_count);
		}

		/* These mix into the output, with the option of chorus and/or delay
		 * emitting into the reverb buffers.  All of it is gated on the effects
		 * switch, as upstream gates its whole effects block: disabling effects
		 * had been leaving chorus and reverb running and only silencing the
		 * insertion processor. */
		if(proc->system_params.effects_enabled) {
			/* The GS system equalizer runs after the insertion effect and
			 * before the system effects -- upstream note: "the system effects
			 * do not pass through it". */
			ss_gs_equalizer_process(proc->equalizer,
			                        proc->equalizer_left, proc->equalizer_right,
			                        out_left, out_right, 0, block_count);
			ss_chorus_process(proc->chorus, chorus, out_left, out_right, reverb, delay, block_count);
			if(proc->delay_active && proc->midi_params.system != SS_SYSTEM_XG) {
				ss_delay_process(proc->delay, delay, out_left, out_right, reverb, block_count);
			}
			ss_reverb_process(proc->reverb, reverb, out_left, out_right, block_count);
		}

		out_left += block_count;
		out_right += block_count;
	}
}

void ss_processor_render_interleaved(SS_Processor *proc,
                                     float *out, uint32_t sample_count) {
	if(!proc || !out) return;

	float *interleave_left = proc->interleave_left;
	float *interleave_right = proc->interleave_right;

	while(sample_count) {
		uint32_t block_count = sample_count > SS_MAX_SOUND_CHUNK ? SS_MAX_SOUND_CHUNK : sample_count;
		sample_count -= block_count;

		ss_processor_render(proc, interleave_left, interleave_right, block_count);

		for(uint32_t i = 0; i < block_count; i++) {
			*out++ = interleave_left[i];
			*out++ = interleave_right[i];
		}
	}
}

/* ── Message queue ───────────────────────────────────────────────────────── */

/* Apply a message now, decoding it exactly as upstream's processMessageInternal
 * does.  The typed entry points below take a timestamp of their own, which they
 * ignore for voice timing; the engine clock is the only voice clock. */
static void process_message_internal(SS_Processor *proc, const uint8_t *data,
                                     size_t length, int channel_offset) {
	if(!proc || !data || length == 0) return;

	const double t = proc->current_time;
	const uint8_t sb = data[0];

	/* SysEx keeps the existing contract: 0xF0 is stripped, other system-common
	 * status bytes are passed through whole. */
	if(sb == 0xF0) {
		if(length >= 2) ss_processor_sysex(proc, data + 1, length - 1, t);
		return;
	}
	if(sb >= 0xF1) {
		ss_processor_sysex(proc, data, length, t);
		return;
	}

	const int ch = (sb & 0x0F) + channel_offset;
	switch(sb & 0xF0) {
		case 0x80:
			if(length >= 2) ss_processor_note_off(proc, ch, data[1], t);
			break;
		case 0x90:
			if(length >= 3) {
				if(data[2] > 0)
					ss_processor_note_on(proc, ch, data[1], data[2], t);
				else
					ss_processor_note_off(proc, ch, data[1], t);
			}
			break;
		case 0xA0:
			if(length >= 3)
				ss_processor_poly_pressure(proc, ch, data[1], data[2], t);
			break;
		case 0xB0:
			if(length >= 3)
				ss_processor_control_change(proc, ch, data[1], data[2], t);
			break;
		case 0xC0:
			if(length >= 2) ss_processor_program_change(proc, ch, data[1], t);
			break;
		case 0xD0:
			if(length >= 2) ss_processor_channel_pressure(proc, ch, data[1], t);
			break;
		case 0xE0:
			if(length >= 3)
				ss_processor_pitch_wheel(proc, ch, (data[2] << 7) | data[1], -1, t);
			break;
		default:
			break;
	}
}

void ss_processor_process_message(SS_Processor *proc, const uint8_t *data,
                                  size_t length, int channel_offset,
                                  double time) {
	if(!proc || !data || length == 0) return;

	if(time <= proc->current_time) {
		process_message_internal(proc, data, length, channel_offset);
		return;
	}

	if(proc->event_queue_count == proc->event_queue_allocated) {
		size_t want = proc->event_queue_allocated ? proc->event_queue_allocated * 2 : 16;
		SS_QueuedMessage *grown = realloc(proc->event_queue, want * sizeof(*grown));
		/* Dropping a scheduled message would desynchronize the song far worse
		 * than applying it a block early, so fall back to immediate dispatch. */
		if(!grown) { process_message_internal(proc, data, length, channel_offset); return; }
		/* Initialize the new elements to zero in case of failure anywhere */
		memset(grown + proc->event_queue_allocated, 0,
		       (want - proc->event_queue_allocated) * sizeof(*grown));
		proc->event_queue = grown;
		proc->event_queue_allocated = want;
	}

	uint8_t *copy = malloc(length);
	if(!copy) { process_message_internal(proc, data, length, channel_offset); return; }
	memcpy(copy, data, length);

	/* Insert in time order.  Upstream sorts the whole queue on every push;
	 * messages arrive in time order in practice, so an insertion from the back
	 * settles in one comparison and keeps equal timestamps in arrival order. */
	size_t at = proc->event_queue_count;
	while(at > 0 && proc->event_queue[at - 1].time > time) {
		proc->event_queue[at] = proc->event_queue[at - 1];
		at--;
	}
	proc->event_queue[at].data = copy;
	proc->event_queue[at].length = length;
	proc->event_queue[at].channel_offset = channel_offset;
	proc->event_queue[at].time = time;
	proc->event_queue_count++;
}

/** Apply every queued message the engine clock has now reached. */
static void drain_event_queue(SS_Processor *proc) {
	if(proc->event_queue_count == 0) return;

	size_t done = 0;
	while(done < proc->event_queue_count &&
	      proc->event_queue[done].time <= proc->current_time) {
		SS_QueuedMessage *q = &proc->event_queue[done];
		process_message_internal(proc, q->data, q->length, q->channel_offset);
		free(q->data);
		done++;
	}
	if(done == 0) return;

	proc->event_queue_count -= done;
	if(proc->event_queue_count)
		memmove(proc->event_queue, proc->event_queue + done,
		        proc->event_queue_count * sizeof(*proc->event_queue));
}

/* ── MIDI event dispatch ─────────────────────────────────────────────────── */

/* Upstream treats a message's timestamp purely as a scheduling key:
 * processMessage() queues anything stamped later than the synthesizer clock and
 * otherwise runs it immediately, and every voice it then touches is stamped with
 * synthCore.currentTime.  The event's own time never reaches a voice.
 *
 * Threading the caller's timestamp down instead put voice clocks on the
 * sequencer's song timeline, which the block-deferred tick leaves one quantum
 * behind the block being rendered.  Anything comparing a voice time against the
 * render clock then fired a block early -- the LFO delay gates most visibly,
 * since a sub-block delay had always elapsed by the voice's first render, so
 * vibrato ran one LFO step ahead of upstream for the life of the note.
 *
 * These entry points therefore ignore their timestamp for voice timing.
 * Scheduling lives one level up, in ss_processor_process_message. */
void ss_processor_note_on(SS_Processor *proc, int ch, int note, int vel, double t) {
	if(vel == 0) {
		ss_processor_note_off(proc, ch, note, t);
		return;
	}
	ch += proc->port_select_channel_offset;
	if(ch < 0 || ch >= proc->channel_count) return;
	ss_channel_note_on(proc->midi_channels[ch], note, vel, proc->current_time);
	ss_processor_event_emit(proc, SS_EVENT_NOTE_ON, ch, note, vel);
}

void ss_processor_note_off(SS_Processor *proc, int ch, int note, double t) {
	(void)t;
	ch += proc->port_select_channel_offset;
	if(ch < 0 || ch >= proc->channel_count) return;
	ss_channel_note_off(proc->midi_channels[ch], note, proc->current_time);
	ss_processor_event_emit(proc, SS_EVENT_NOTE_OFF, ch, note, 0);
}

void ss_processor_control_change(SS_Processor *proc, int ch, int cc, int val, double t) {
	(void)t;
	ch += proc->port_select_channel_offset;
	if(ch < 0 || ch >= proc->channel_count) return;
	ss_channel_controller(proc->midi_channels[ch], cc, val, proc->current_time);
	ss_processor_efx_control(proc, ch, cc, val);
	ss_processor_event_emit(proc, SS_EVENT_CONTROLLER_CHANGE, ch, cc, val);
}

void ss_processor_program_change(SS_Processor *proc, int ch, int program, double t) {
	(void)t;
	ch += proc->port_select_channel_offset;
	if(ch < 0 || ch >= proc->channel_count) return;
	ss_channel_program_change(proc->midi_channels[ch], program);
	ss_processor_event_emit(proc, SS_EVENT_PROGRAM_CHANGE, ch, program, 0);
}

void ss_processor_pitch_wheel(SS_Processor *proc, int ch, int value, int midi_note, double t) {
	(void)t;
	ch += proc->port_select_channel_offset;
	if(ch < 0 || ch >= proc->channel_count) return;
	ss_channel_pitch_wheel(proc->midi_channels[ch], value, midi_note, proc->current_time);
	/* A per-note pitch wheel is not an EFX control source (upstream passes off
	 * for it), so it never re-triggers the current control offsets. */
	ss_processor_efx_control(proc, ch, midi_note == -1 ? SS_EFX_CONTROL_PITCH_BEND : SS_EFX_CONTROL_OFF,
	                         value);
	ss_processor_event_emit(proc, SS_EVENT_PITCH_WHEEL, ch, value, midi_note);
}

void ss_processor_channel_pressure(SS_Processor *proc, int ch, int pressure, double t) {
	(void)t;
	ch += proc->port_select_channel_offset;
	if(ch < 0 || ch >= proc->channel_count) return;
	/* Store channel pressure in a dedicated controller slot above CC127.
	 * 14-bit value at NON_CC_INDEX_OFFSET + SS_MODSRC_CHANNEL_PRESSURE. */
	SS_MIDIChannel *mch = proc->midi_channels[ch];
	mch->midi_controllers[NON_CC_INDEX_OFFSET + SS_MODSRC_CHANNEL_PRESSURE] = (int16_t)(pressure << 7);
	ss_channel_compute_modulators_for(mch, proc->current_time, 0,
	                                  SS_MODSRC_CHANNEL_PRESSURE);
	ss_channel_recompute_matrix(mch);
	ss_processor_efx_control(proc, ch, SS_EFX_CONTROL_CHANNEL_PRESSURE, pressure);
}

void ss_processor_poly_pressure(SS_Processor *proc, int ch, int note, int pressure, double t) {
	(void)t;
	ch += proc->port_select_channel_offset;
	if(ch < 0 || ch >= proc->channel_count) return;
	/* Apply poly pressure to matching voices */
	SS_MIDIChannel *mch = proc->midi_channels[ch];
	if(note >= 0 && note < 128) mch->poly_pressures[note] = (uint8_t)pressure;
	for(size_t i = 0; i < mch->voice_count; i++) {
		if(mch->voices[i]->midi_note == note) {
			mch->voices[i]->pressure = pressure;
			ss_voice_compute_modulators_for(mch->voices[i], mch, proc->current_time,
			                                0, SS_MODSRC_POLY_PRESSURE);
		}
	}
	ss_channel_recompute_matrix(mch);
}

/* ── System reset ────────────────────────────────────────────────────────── */

/* ── GS EFX control sources ──────────────────────────────────────────────── */

/* The defaults of GSInsertionBlock: both sources off, both depths 0%, no value
 * held.  Called from the reset paths and from creation (a calloc would leave
 * the depths at 0, which means -100% instead of no range). */
void ss_processor_reset_efx_control(SS_Processor *proc) {
	proc->efx_control_source1 = SS_EFX_CONTROL_OFF;
	proc->efx_control_depth1 = SS_EFX_CONTROL_DEFAULT_DEPTH;
	proc->efx_control_source2 = SS_EFX_CONTROL_OFF;
	proc->efx_control_depth2 = SS_EFX_CONTROL_DEFAULT_DEPTH;
	proc->efx_control_value1 = 0;
	proc->efx_control_value2 = 0;
}

/* GSInsertionBlock.updateControl: the two current offsets go to the running
 * type, which adds them to the parameters it is wired to.  Also how an EFX
 * type change keeps its control state -- upstream calls this before the new
 * type's reset, so a reset settles at the speed the offsets select. */
void ss_processor_apply_efx_control(SS_Processor *proc) {
	const SS_InsertionProcessor *ins = proc->insertion;
	if(!ins || !ins->set_control) return;
	ins->set_control((SS_InsertionProcessor *)ins,
	                 ss_efx_control_offset(proc->efx_control_depth1, proc->efx_control_value1),
	                 ss_efx_control_offset(proc->efx_control_depth2, proc->efx_control_value2));
}

/* MIDIChannel.efxControl: only channels routed through the insertion block feed
 * its control sources, and only control changes 1-95, channel pressure and
 * pitch bend are sources at all (GSInsertionBlock.setControllerValue).  The
 * current depths apply from the next matching controller on. */
static void ss_processor_efx_control(SS_Processor *proc, int ch, int source, int value) {
	if(source == SS_EFX_CONTROL_OFF) return;
	if((source < 1 || source > 95) &&
	   source != SS_EFX_CONTROL_CHANNEL_PRESSURE &&
	   source != SS_EFX_CONTROL_PITCH_BEND) return;
	if(ch < 0 || ch >= proc->channel_count) return;
	const SS_MIDIChannel *mch = proc->midi_channels[ch];
	if(!mch || !mch->midi_params.efx_assign) return;

	/* Pitch bend is centered, like the hardware's -64..63 range. */
	const int signed_value = source == SS_EFX_CONTROL_PITCH_BEND ? ((value - 8192) >> 6) : value;
	bool matched = false;
	if(source == (int)proc->efx_control_source1) {
		proc->efx_control_value1 = (int8_t)signed_value;
		matched = true;
	}
	if(source == (int)proc->efx_control_source2) {
		proc->efx_control_value2 = (int8_t)signed_value;
		matched = true;
	}
	if(matched) ss_processor_apply_efx_control(proc);
}

void ss_processor_update_active_effects(SS_Processor *proc) {
	if(!proc) return;

	if(!proc->system_params.insertion_effect_lock) {
		bool any_efx = false;
		for(int i = 0; i < proc->channel_count; i++) {
			const SS_MIDIChannel *ch = proc->midi_channels[i];
			if(ch && ch->midi_params.efx_assign) { any_efx = true; break; }
		}
		proc->insertion_active = any_efx;
	}

	if(!proc->system_params.delay_lock) {
		bool active = false;
		if(proc->midi_params.system != SS_SYSTEM_XG) {
			active = ss_chorus_has_delay_send(proc->chorus) ||
			         (proc->insertion && proc->insertion->send_level_to_delay > 0.0f);
			for(int i = 0; !active && i < proc->channel_count; i++) {
				const SS_MIDIChannel *ch = proc->midi_channels[i];
				if(ch && ch->midi_controllers[SS_MIDCON_VARIATION_DEPTH] > 0)
					active = true;
			}
		}
		proc->delay_active = active;
	}
}

/* Upstream's reset(system): the target system is applied before the channels
 * are reset, so every channel adopts the drum map, portamento default and
 * default bank of the mode it is switching *into*.  A mode-set SysEx carries
 * its own system; a plain reset takes the default (GS). */
void ss_processor_system_reset_to(SS_Processor *proc, SS_MIDISystem system) {
	if(!proc) return;

	/* Upstream's reset() calls stopAll() before touching a single
	 * parameter: stopAllNotes(force=false) on every channel, so every
	 * sounding voice is released gracefully at the render clock (the
	 * same path CC 121 takes).  A mode-set SysEx arriving mid-song
	 * silences what was already ringing. */
	for(int i = 0; i < proc->channel_count; i++) {
		SS_MIDIChannel *ch = proc->midi_channels[i];
		if(!ch) continue;
		ss_channel_all_notes_off(ch, proc->current_time);
	}

	/* Global state first, channels after.  A channel reset reads the MIDI
	 * system to pick its drum map, its portamento default and its default
	 * bank, so resetting channels before the system would have them adopt
	 * the outgoing mode.  Upstream orders it the same way. */
	ss_processor_set_midi_parameter(proc, SS_GLOBAL_MIDI_SYSTEM,
	                                (double)system);
	ss_processor_set_midi_volume(proc, 1.0);
	ss_processor_set_midi_parameter(proc, SS_GLOBAL_MIDI_PAN, 0.0);
	ss_processor_set_midi_parameter(proc, SS_GLOBAL_MIDI_KEY_SHIFT, 0.0);
	ss_processor_set_midi_parameter(proc, SS_GLOBAL_MIDI_FINE_TUNE, 0.0);

	/* Drop any MIDI Tuning Standard grid back to "no change". */
	if(proc->tunings) {
		for(int i = 0; i < 128; i++) {
			if(!proc->tunings[i]) continue;
			for(int n = 0; n < 128; n++) {
				proc->tunings[i][n].midi_note = -1;
				proc->tunings[i][n].cent_tuning = 0.0f;
			}
		}
	}

	proc->port_select_channel_offset = 0;
	/* Channel resets restore every rx channel to its own number. */
	proc->custom_channel_numbers = false;

	/* Upstream's reset() resets the three GS effect processors themselves
	 * before re-applying the default macros: their reset() empties every
	 * audio line, so an unlocked effect's wet tail dies along with the
	 * notes -- a mode-set SysEx arriving mid-song cuts it.  Locked effects
	 * keep their line and settings.
	 *
	 * The macros go on top of the reset defaults: each is skipped when its
	 * effect is locked, as upstream's setReverbMacro, setChorusMacro,
	 * setDelayMacro and resetInsertion all return early on their lock.
	 * Re-applying the reverb macro also clears that effect's two pre-delay
	 * lines, because its character setter always does. */

	// Hall2 default
	if(!proc->system_params.reverb_lock) {
		ss_reverb_reset(proc->reverb);
		ss_reverb_set_macro(proc->reverb, 4);
	}
	// Chorus3 default
	if(!proc->system_params.chorus_lock) {
		ss_chorus_reset(proc->chorus);
		ss_chorus_set_macro(proc->chorus, 2);
	}
	// Delay1 default
	if(!proc->system_params.delay_lock) {
		ss_delay_reset(proc->delay);
		ss_delay_set_macro(proc->delay, 0);
	}

	/* The equalizer resets, and its four parameters go back to the
	 * defaults, unless it is locked -- upstream gates this on
	 * gsEqualizerLock, separately from the three macros above. */
	if(!proc->system_params.equalizer_lock)
		ss_gs_equalizer_reset(proc->equalizer);

	/* Reset insertion: free old processor, create default Thru */
	if(!proc->system_params.insertion_effect_lock) {
		ss_insertion_free(proc->insertion);
		proc->insertion = ss_insertion_create(0x0000, proc->sample_rate, SS_MAX_SOUND_CHUNK);
		if(proc->insertion) {
			proc->insertion->send_level_to_reverb = (40.0 / 128.0) * EFX_SENDS_GAIN_CORRECTION;
			proc->insertion->send_level_to_chorus = 0.0f;
			proc->insertion->send_level_to_delay = 0.0f;
		}
		ss_processor_reset_efx_control(proc);
		proc->insertion_active = false;
	}

	/* Reset the XG effect blocks to their defaults (upstream reset() resets
	 * them regardless of the target system). Variation defaults to insertion
	 * connection, part 127.  Each block is skipped when its own XG lock is set
	 * -- upstream gates these on xgReverbLock / xgChorusLock / xgVariationLock
	 * / xgInsertionLock, which are separate flags from the GS locks above.  An
	 * insertion unit also drops its part binding, like upstream's
	 * DefaultXGInsertion.reset override. */
	if(!proc->system_params.xg_reverb_lock && proc->xg_reverb)
		ss_xg_block_reset(proc->xg_reverb);
	if(!proc->system_params.xg_chorus_lock && proc->xg_chorus)
		ss_xg_block_reset(proc->xg_chorus);
	if(!proc->system_params.xg_variation_lock && proc->xg_variation) {
		ss_xg_block_reset(proc->xg_variation);
		proc->xg_variation->part_number = 127;
		proc->xg_variation_insertion = true;
	}
	if(!proc->system_params.xg_insertion_lock) {
		for(int i = 0; i < SS_XG_INSERTION_COUNT; i++) {
			if(!proc->xg_insertion[i]) continue;
			ss_xg_block_reset(proc->xg_insertion[i]);
			proc->xg_insertion[i]->part_number = 127;
		}
	}

	/* Reset GS user drums -- before the channels, so a channel reset that
	 * re-resolves into a user kit sees the default bindings. */
	if(!proc->system_params.user_drum_lock) {
		for(int i = 0; i < SS_USER_DRUM_SET_COUNT; i++)
			ss_user_drum_set_reset(&proc->user_drum_sets[i]);
	}

	for(int i = 0; i < proc->channel_count; i++) {
		SS_MIDIChannel *ch = proc->midi_channels[i];
		if(!ch) continue;
		ch->midi_params.efx_assign = false;
		/* Sounding voices were already released by the stop-all at the top
		 * of this function (upstream reset() -> stopAll(), force=false).
		 * The channel reset below only restores parameters; it never
		 * touches voices. */
		ss_channel_reset(ch);
		/* The channel reset picks up the drum map, the default bank for the
		 * new system and program 0 (and with it the preset), so forcing bank
		 * and program here would only overwrite them with the GS values. */
	}

	/* Upstream unconditionally stops the GS delay at the end of a reset --
	 * "the GS delay stops at a reset, and its reset above leaves no tail
	 * for later": the per-sample send accumulator empties and delay_active
	 * drops.  A locked delay kept its line above; the active-effect update
	 * that follows can switch the delay back on. */
	proc->delay_active = false;
	memset(proc->gs_delay_send, 0, sizeof(proc->gs_delay_send));

	ss_processor_update_active_effects(proc);

	ss_processor_event_emit(proc, SS_EVENT_STOP_ALL, -1, 0, 0);
}

void ss_processor_system_reset(SS_Processor *proc) {
	ss_processor_system_reset_to(proc, SS_SYSTEM_GS);
}

void ss_processor_set_midi_volume(SS_Processor *proc, double volume) {
	/* The parameter holds the raw 0..1 value; the GM2 section 4.1 square is
	 * applied once, where the channel gain is built (see parameters.c).
	 * Applying a curve here on top of that square makes every volume-bearing
	 * SysEx far too quiet.
	 */
	ss_processor_set_midi_parameter(proc, SS_GLOBAL_MIDI_GAIN, volume);
}
