/**
 * stereo_delay.c
 * Stereo Delay (0x0150) — the Sound Canvas VA model. Port of upstream
 * effects/gs/implementation/dsp/effects/stereo_delay.ts: a delay per channel
 * with the HF damp in the loop.  The feedback goes back into its own line
 * (normal) or the other one (cross).  An inverted output is also 6 dB quieter,
 * on the hardware too.  Parameters: 1 delay left, 2 delay right (Dly3 column),
 * 3 feedback, 4 feedback mode (normal, cross), 5 phase left, 6 phase right
 * (normal, invert), 8 HF damp, 16 balance, 17 low gain, 18 high gain, 20
 * level.  EFX control source 1 modulates the feedback, source 2 the balance.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "../blocks/delay.h"
#include "../blocks/stereo_output.h"

typedef struct {
	SS_InsertionProcessor base;
	uint8_t parameters[20];
	uint8_t param_max[20];
	int8_t control[2];
	SS_GSTapDelay delay_l, delay_r;
	SS_GSStereoOutput output;
	bool cross;
	double feedback, phase_l, phase_r;
} SS_StereoDelayFX;

static const uint8_t SD_DEFAULTS[20] = {
	0x65, 0x74, 0x58, 0x01, 0x00, 0x00, 0x00, 0x7f, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x30, 0x40, 0x40, 0x00, 0x7f
};

static int sd_controlled(const SS_StereoDelayFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void sd_update(SS_StereoDelayFX *e) {
	const uint8_t *p = e->parameters;
	ss_gs_tap_delay_set_tap(&e->delay_l, 0, ss_efx_delay3(p[0]));
	ss_gs_tap_delay_set_tap(&e->delay_r, 0, ss_efx_delay3(p[1]));
	e->feedback = ss_efx_feedback_gain(sd_controlled(e, 0, 2));
	e->cross = p[3] == 1;
	/* An inverted output of the hardware is also 6 dB down. */
	e->phase_l = p[4] == 1 ? -0.5 : 1;
	e->phase_r = p[5] == 1 ? -0.5 : 1;
	const double damp = ss_efx_hf_damp(p[7]);
	ss_gs_tap_delay_set_hf_damp(&e->delay_l, damp);
	ss_gs_tap_delay_set_hf_damp(&e->delay_r, damp);
	ss_gs_stereo_output_set(&e->output, sd_controlled(e, 1, 15), p[16], p[17],
		ss_efx_level_gain(p[19]) * SS_EFX_STAGE_GAIN);
}

static void sd_clear(SS_StereoDelayFX *e) {
	ss_gs_tap_delay_clear(&e->delay_l);
	ss_gs_tap_delay_clear(&e->delay_r);
	ss_gs_stereo_output_clear(&e->output);
}

static void sd_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_StereoDelayFX *e = (SS_StereoDelayFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		const double l = iL[i];
		const double r = iR[i];
		if(e->cross) {
			/* The shared stage runs the left chain one 32 kHz sample behind
			 * the right one, so the left echo reaches the right line two
			 * samples later and the right echo reaches the left line in the
			 * same sample. */
			ss_gs_tap_delay_process(&e->delay_r, r * SS_EFX_LINE_INPUT +
				ss_gs_tap_delay_feedback(&e->delay_l, 2) * e->feedback);
			ss_gs_tap_delay_process(&e->delay_l, l * SS_EFX_LINE_INPUT +
				e->delay_r.output[0] * e->feedback);
		} else {
			ss_gs_tap_delay_process(&e->delay_l, l * SS_EFX_LINE_INPUT +
				ss_gs_tap_delay_feedback(&e->delay_l, 1) * e->feedback);
			ss_gs_tap_delay_process(&e->delay_r, r * SS_EFX_LINE_INPUT +
				ss_gs_tap_delay_feedback(&e->delay_r, 1) * e->feedback);
		}
		ss_gs_stereo_output_process(&e->output, l, e->phase_l * e->delay_l.output[0],
			r, e->phase_r * e->delay_r.output[0]);
		const double ol = e->output.left;
		const double or = e->output.right;
		oL[start + i] = (float)((double)oL[start + i] + ol);
		oR[start + i] = (float)((double)oR[start + i] + or);
		const double send = (ol + or) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + send * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + send * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + send * del);
	}
}

static void sd_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_StereoDelayFX *e = (SS_StereoDelayFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v > e->param_max[idx]) return;
	e->parameters[idx] = (uint8_t)v;
	sd_update(e);
}

static void sd_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_StereoDelayFX *e = (SS_StereoDelayFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	sd_update(e);
}

static void sd_reset(SS_InsertionProcessor *self) {
	SS_StereoDelayFX *e = (SS_StereoDelayFX *)self;
	memcpy(e->parameters, SD_DEFAULTS, sizeof(SD_DEFAULTS));
	sd_clear(e);
	sd_update(e);
}

static void sd_free(SS_InsertionProcessor *self) {
	SS_StereoDelayFX *e = (SS_StereoDelayFX *)self;
	ss_gs_tap_delay_free(&e->delay_l);
	ss_gs_tap_delay_free(&e->delay_r);
	free(e);
}

SS_InsertionProcessor *ss_insertion_stereo_delay_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_StereoDelayFX *e = (SS_StereoDelayFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = sd_process;
	e->base.set_parameter = sd_set_param;
	e->base.set_control = sd_set_control;
	e->base.reset = sd_reset;
	e->base.free = sd_free;
	memset(e->param_max, 0x7f, sizeof(e->param_max));
	/* The feedback mode and both phases are two-way switches. */
	e->param_max[3] = e->param_max[4] = e->param_max[5] = 1;
	const double sr = (double)sample_rate;
	/* The Dly3 column runs to 500 ms. */
	if(!ss_gs_tap_delay_init(&e->delay_l, sr, 1, 500.0)) {
		free(e);
		return NULL;
	}
	if(!ss_gs_tap_delay_init(&e->delay_r, sr, 1, 500.0)) {
		ss_gs_tap_delay_free(&e->delay_l);
		free(e);
		return NULL;
	}
	/* A single-tap delay's echo is the damped one. */
	ss_gs_tap_delay_set_damp_taps(&e->delay_l, true);
	ss_gs_tap_delay_set_damp_taps(&e->delay_r, true);
	ss_gs_stereo_output_init(&e->output, sr);
	sd_reset(&e->base);
	return &e->base;
}
