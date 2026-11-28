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
	const SS_MIDISystem system = ch->synth ? ch->synth->midi_params.system
	                                       : SS_SYSTEM_GS;
	/* XG/GM2 choose drums by the bank alone: a leftover GM/GS drum request
	 * becomes the drum bank, it does not force drums on the next selection.
	 * Keyed on the request flag, not the audible one -- a part that already
	 * resolved to a melodic preset must keep selecting melodically. */
	if(ch->patch_is_gm_gs_drum && ss_midi_system_is_xg_family(system)) {
		ch->patch_is_gm_gs_drum = false;
		ch->bank_lsb = 0;
		ch->bank_msb = (uint8_t)ss_drum_bank_for_system(system);
	}
	/* XG: a part in normal mode switched to a drum kit uses Drum Setup 2.
	 * A melodic voice brings it back to normal.  Part 10 keeps Drum Setup 1,
	 * and a part in the plain drum mode (no setup) is left alone. */
	if(ch->synth && system == SS_SYSTEM_XG && (ch->channel_number % 16) != 9) {
		const bool is_drum_kit = ss_bank_selects_xg_drum_kit(ch->bank_msb);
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
	                                                ch->patch_is_gm_gs_drum);
	if(p) {
		ch->preset = p;
		/* Drums first: SC resets drum params on program change */
		ss_channel_set_drum_flag(ch, ss_preset_is_drum(p));
		ss_channel_reset_drum_params(ch);
		if(ch->synth && ch->synth->options.preload_instruments) ss_preset_precache(p);
	}

	/* GS user drum set: commit the stored key bindings into the channel drum
	 * params. SCVA plays nothing until this commit is sent, even if the kit
	 * was selected before the edits.
	 * Upstream reads this off the *resolved* preset because getPreset swaps in
	 * a UserDrumSet pseudo-preset when a GS drum request has no bank kit at the
	 * exact bank:program (all GS parts but the SC-55 map, bank LSB 1).  The C
	 * port keeps user kits outside the bank manager -- see ch->user_drum_set --
	 * so apply that substitution here and test the request instead. */
	const bool bank_has_kit = p && p->is_gm_gs_drum && p->program == ch->program;
	const bool user_drum_request = ch->program == SS_GS_USER_DRUM_1 ||
	                               ch->program == SS_GS_USER_DRUM_2;
	if(!ss_midi_system_is_xg_family(system) && ch->patch_is_gm_gs_drum &&
	   ch->bank_lsb != 1 && !bank_has_kit && user_drum_request &&
	   !proc->system_params.drum_lock) {
		ch->user_drum_set = (ch->program == SS_GS_USER_DRUM_2) ? 1 : 0;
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
