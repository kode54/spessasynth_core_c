/*
 * feedback_pitch_shifter.c
 * Fb P.Shifter (0x0161) — the Sound Canvas VA model.  Port of upstream
 * effects/gs/implementation/dsp/effects/feedback_pitch_shifter.ts: one
 * shifted voice whose output feeds back into its input (the 20 Hz DC blocker
 * in the loop), so the pitch steps up or down with every pass.  Parameters:
 * 1 coarse, 2 fine, 3 feedback, 4 pre delay, 5 mode, 6 pan, 16 balance, 17
 * low gain, 18 high gain, 20 level.  EFX control source 1 modulates the
 * coarse pitch, source 2 the feedback.
 */

#include "../insertion_internal.h"
#include "../conversion.h"
#include "../glue.h"
#include "pitch_shifter_effect.h"

static const uint8_t FEEDBACK_DEFAULTS[20] = {
	0x47, 0x40, 0x54, 0x5f, 0x02, 0x40, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x3a, 0x00, 0x7f
};

static void feedback_update(SS_PitchShifterFX *self) {
	const uint8_t *p = self->parameters;
	/* The coarse pitch is 40-76 (-24 to +12 semitones); a control source
	 * that pushes past either end is held there. */
	int coarse = ss_efx_pitch_shifter_controlled(self, 0, 0);
	if(coarse < 40) coarse = 40;
	if(coarse > 76) coarse = 76;
	ss_gs_pitch_shifter_set_voice(&self->shifter, 0,
		ss_efx_pitch_ratio(coarse, p[1]), ss_efx_pitch_window(p[4]));
	ss_gs_pitch_shifter_set_feedback(&self->shifter,
		ss_efx_pitch_feedback_gain(ss_efx_pitch_shifter_controlled(self, 1, 2)));
	ss_gs_pitch_shifter_set_pre_delay(&self->shifter, 0, ss_efx_pre_delay(p[3]));
	self->gainsL[0] = ss_efx_pan_left(p[5]);
	self->gainsR[0] = ss_efx_pan_right(p[5]);
	ss_gs_stereo_output_set(&self->out, p[15], p[16], p[17],
		ss_efx_level_gain(p[19]) * SS_EFX_STAGE_GAIN);
}

SS_InsertionProcessor *ss_insertion_feedback_pitch_shifter_create(uint32_t type,
	uint32_t sample_rate, uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_PitchShifterFX *e = (SS_PitchShifterFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	ss_efx_pitch_shifter_effect_init(e, type, sample_rate, FEEDBACK_DEFAULTS, 1);
	e->inputGain = 127.0 / 128.0;
	e->fine_parameters[0] = 1;
	e->param_max[0] = 76;
	e->param_max[4] = 4;
	e->param_min[0] = 40;
	e->update = feedback_update;
	e->base.reset(&e->base);
	return &e->base;
}
