/*
 * two_voice_pitch_shifter.c
 * 2Voice Pitch Shifter (0x0160) — the Sound Canvas VA model.  Port of
 * upstream effects/gs/implementation/dsp/effects/two_voice_pitch_shifter.ts:
 * two shifted voices with their own pitch, pre delay and pan, mixed by the
 * level balance (A on its dry side, B on its wet side).  Parameters: 1 coarse
 * A, 2 fine A, 3 pre delay A, 4 pan A, 5 coarse B, 6 fine B, 7 pre delay B,
 * 8 pan B, 9 mode, 10 level balance (A to B), 16 balance, 17 low gain, 18
 * high gain, 20 level.  EFX control source 1 modulates the coarse pitch of A,
 * source 2 that of B.
 */

#include "../insertion_internal.h"
#include "../conversion.h"
#include "../glue.h"
#include "pitch_shifter_effect.h"

static const uint8_t TWO_VOICE_DEFAULTS[20] = {
	0x47, 0x3e, 0x00, 0x7f, 0x3b, 0x42, 0x00, 0x00, 0x02, 0x40,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x30, 0x40, 0x40, 0x00, 0x5f
};

static void two_voice_update(SS_PitchShifterFX *self) {
	const uint8_t *p = self->parameters;
	const double window = ss_efx_pitch_window(p[8]);
	for(unsigned voice = 0; voice < 2; voice++) {
		const int base = 4 * (int)voice;
		/* The coarse pitches are 40-76 (-24 to +12 semitones); a control
		 * source that pushes past either end is held there. */
		int coarse = ss_efx_pitch_shifter_controlled(self, (int)voice, base);
		if(coarse < 40) coarse = 40;
		if(coarse > 76) coarse = 76;
		ss_gs_pitch_shifter_set_voice(&self->shifter, voice,
			ss_efx_pitch_ratio(coarse, p[base + 1]), window);
		ss_gs_pitch_shifter_set_pre_delay(&self->shifter, voice,
			ss_efx_pre_delay(p[base + 2]));
		/* The level balance: A on its dry side, B on its wet side. */
		const double level = voice == 0
			? ss_efx_balance_dry(p[9]) : ss_efx_balance_wet(p[9]);
		self->gainsL[voice] = level * ss_efx_pan_left(p[base + 3]);
		self->gainsR[voice] = level * ss_efx_pan_right(p[base + 3]);
	}
	ss_gs_stereo_output_set(&self->out, p[15], p[16], p[17],
		ss_efx_level_gain(p[19]) * SS_EFX_STAGE_GAIN);
}

SS_InsertionProcessor *ss_insertion_two_voice_pitch_shifter_create(uint32_t type,
	uint32_t sample_rate, uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_PitchShifterFX *e = (SS_PitchShifterFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	ss_efx_pitch_shifter_effect_init(e, type, sample_rate, TWO_VOICE_DEFAULTS, 2);
	/* Twice Fb P.Shifter's input: the program adds the 127/128 input to
	 * itself, on the SC-88Pro too (its wet is 6 dB above Fb's). */
	e->inputGain = 1.0 + 127.0 / 128.0;
	e->fine_parameters[0] = 1;
	e->fine_parameters[1] = 5;
	e->param_max[0] = 76;
	e->param_max[4] = 76;
	e->param_max[8] = 4;
	e->param_min[0] = 40;
	e->param_min[4] = 40;
	e->update = two_voice_update;
	e->base.reset(&e->base);
	return &e->base;
}
