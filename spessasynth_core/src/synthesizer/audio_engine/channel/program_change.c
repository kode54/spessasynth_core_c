/**
 * program_change.c
 * Per-MIDI-channel program change handler.
 * Port of program_change.ts.
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>
#if __has_include(<spessasynth_core/spessasynth.h>)
#include <spessasynth_core/midi_enums.h>
#include <spessasynth_core/synth.h>
#else
#include "spessasynth/midi/midi_enums.h"
#include "spessasynth/synthesizer/synth.h"
#endif

/* ── Program change ──────────────────────────────────────────────────────── */

extern void ss_channel_reset_drum_params(SS_MIDIChannel *ch);
extern void ss_preset_precache(SS_BasicPreset *p);

void ss_channel_program_change(SS_MIDIChannel *ch, int program) {
	if(ch->system_params.preset_lock) return;
	/* XG/GM2 choose drums by the bank alone; a set drum flag becomes the drum bank. */
	if(ch->drum_channel && ch->synth && ch->synth->midi_params.system == SS_SYSTEM_XG) {
		ch->drum_channel = false;
		ch->bank_lsb = 0;
		ch->bank_msb = 127;
	}
	/* XG: a non-drum part switched to a drum kit uses Drum Setup 2 (map 3);
	 * a melodic voice brings it back to normal. Part 10 keeps Drum Setup 1. */
	if(ch->synth && ch->synth->midi_params.system == SS_SYSTEM_XG &&
	   (ch->channel_number % 16) != 9) {
		const bool is_drum_kit = ch->bank_msb == 120 || ch->bank_msb == 127 || ch->bank_msb == 126;
		if(ch->midi_params.drum_map == SS_MELODIC_MAP && is_drum_kit)
			ch->midi_params.drum_map = SS_DEFAULT_XG_DRUM_MAP + 1;
		else if(ch->midi_params.drum_map == SS_DEFAULT_XG_DRUM_MAP + 1 && !is_drum_kit)
			ch->midi_params.drum_map = SS_MELODIC_MAP;
	}
	ch->program = (uint8_t)(program & 0x7F);
	/* Look up preset in the soundbank(s) via processor */
	struct SS_Processor *proc = ch->synth;
	if(!proc) return;
	ch->user_drum_set = -1; /* cleared unless a user drum kit is selected below */
	SS_BasicPreset *p = ss_processor_resolve_preset(proc, ch->channel_number,
	                                                ch->program, ch->bank_msb, ch->bank_lsb,
	                                                ch->drum_channel);
	if(p) {
		ch->preset = p;
		/* SC resets drum params on program change */
		bool is_drum_preset = ss_preset_is_drum(p);
		if(ch->drum_channel != is_drum_preset) {
			ch->drum_channel = is_drum_preset;
		}
		ss_channel_reset_drum_params(ch);
		if(ch->synth && ch->synth->options.preload_instruments) ss_preset_precache(p);
	}

	/* GS user drum set: commit the stored key bindings into the channel drum
	 * params. SCVA plays nothing until this commit is sent, even if the kit
	 * was selected before the edits. */
	if(proc->midi_params.system == SS_SYSTEM_GS && ch->drum_channel &&
	   (ch->program == SS_GS_USER_DRUM_1 || ch->program == SS_GS_USER_DRUM_2) &&
	   !proc->system_params.drum_lock) {
		ch->user_drum_set = ch->program - SS_GS_USER_DRUM_1;
		if(!ch->preset)
			ch->preset = ss_processor_resolve_preset(proc, ch->channel_number, 0, 0, 0, true);
		const SS_UserDrumSet *uds = &proc->user_drum_sets[ch->user_drum_set];
		for(int i = 0; i < 128; i++) {
			const SS_UserDrumKey *b = &uds->keys[i];
			SS_DrumParameters *dp = &ch->drum_params[i];
			/* SC-55 map (source set 1) uses 100 cents, SC-88+ uses 50. */
			dp->pitch = b->pitch_coarse * (b->source_drum_set == 1 ? 100.0 : 50.0) + b->pitch_fine;
			dp->gain = b->level / 120.0;
			dp->exclusive_class = b->assign_group;
			dp->pan = b->pan;
			dp->reverb_gain = b->reverb_send / 127.0;
			dp->chorus_gain = b->chorus_send / 127.0;
			dp->delay_gain = b->variation_send / 127.0;
			dp->rx_note_on = b->rx_note_on;
			dp->rx_note_off = b->rx_note_off;
		}
	}
}
