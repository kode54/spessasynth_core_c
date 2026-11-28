/**
 * space_d.c
 * Space D (0x0143) — the Sound Canvas VA model. Port of upstream
 * effects/gs/implementation/dsp/effects/space_d.ts: the stereo modulated
 * delay stage with two reads per line, the right line's reads half a 32 kHz
 * sample later.  Each output is the difference of the two lines' reads, so a
 * centred input partly cancels.  Parameters: 1 pre delay, 2 rate (Rate1
 * column), 3 depth, 4 phase, 16 balance, 17 low gain, 18 high gain,
 * 20 level.  EFX control source 1 modulates the rate, source 2 the balance.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "stereo_modulated_delay.h"

/* The right line's extra delay: 16 samples at 32 kHz. */
#define SD_RIGHT_MS (16.0 * SS_EFX_STEP_MS)

static const uint8_t SD_DEFAULTS[20] = {
	0x20, 0x08, 0x7f, 0x5a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x40, 0x00, 0x60
};

static void sd_update(SS_StereoModDelayFX *self) {
	const uint8_t *p = self->parameters;
	ss_gs_lfo_set_rate(&self->lfo,
		ss_efx_rate1(ss_efx_stereo_mod_delay_controlled(self, 0, 1)));
	/* A quarter of the chorus depth. */
	const double depth = ss_efx_modulation_depth(p[2]) / 4.0;
	const double pre = ss_efx_pre_delay(p[0]);
	for(int read = 0; read < 2; read++) {
		ss_gs_mod_delay_set_pre_delay(&self->delay_l, read,
			pre + read * SS_EFX_STEP_MS);
		ss_gs_mod_delay_set_pre_delay(&self->delay_r, read,
			pre + SD_RIGHT_MS + (read - 1) * SS_EFX_STEP_MS);
		ss_gs_mod_delay_set_depth(&self->delay_l, read, depth);
		ss_gs_mod_delay_set_depth(&self->delay_r, read, depth);
		ss_gs_mod_delay_set_phase(&self->delay_r, read, ss_efx_chorus_phase(p[3]));
	}
	ss_efx_stereo_mod_delay_set_output(self,
		ss_efx_stereo_mod_delay_controlled(self, 1, 15), p[16], p[17], p[19]);
}

static void sd_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_StereoModDelayFX *e = (SS_StereoModDelayFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		const double phase = ss_gs_lfo_process(&e->lfo);
		const double l = iL[i];
		const double r = iR[i];
		ss_gs_mod_delay_process(&e->delay_l, l * SS_EFX_LINE_INPUT, phase);
		ss_gs_mod_delay_process(&e->delay_r, r * SS_EFX_LINE_INPUT, phase);
		/* The left output reads the right line's far read one sample late and
		 * the right line's near read one sample early. */
		ss_gs_stereo_output_process(&e->output, l,
			e->delay_l.output[0] - e->delay_r.output[0],
			r, e->delay_r.output[1] - e->delay_l.output[1]);
		const double ol = e->output.left;
		const double or = e->output.right;
		oL[start + i] = (float)((double)oL[start + i] + ol);
		oR[start + i] = (float)((double)oR[start + i] + or);
		const double mono = (ol + or) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

SS_InsertionProcessor *ss_insertion_space_d_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_StereoModDelayFX *e = (SS_StereoModDelayFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	if(!ss_efx_stereo_mod_delay_init(e, type, sample_rate, SD_DEFAULTS, sd_update, 2)) {
		free(e);
		return NULL;
	}
	/* Both lines' second read goes to the far output, not the near one. */
	e->base.process = sd_process;
	e->base.reset(&e->base);
	return &e->base;
}
