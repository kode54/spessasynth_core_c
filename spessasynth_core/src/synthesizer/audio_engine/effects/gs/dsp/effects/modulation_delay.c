/**
 * modulation_delay.c
 * Mod Delay (0x0151) — the Sound Canvas VA model. Port of upstream
 * effects/gs/implementation/dsp/effects/modulation_delay.ts: Stereo Delay's
 * lines (feedback normal or cross, HF damp in the loop), each damped tap
 * written into a modulation line that an LFO reads (the right one offset by the
 * phase).  True stereo, as on the SC-88Pro.  The modulation swings four times
 * as far as a chorus.  Parameters: 1 delay left, 2 delay right (Dly3 column),
 * 3 feedback, 4 feedback mode (normal, cross), 5 rate (Rate1 column), 6 depth,
 * 7 phase, 8 HF damp, 16 balance, 17 low gain, 18 high gain, 20 level.  EFX
 * control source 1 modulates the rate, source 2 the balance.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "../blocks/delay.h"
#include "../blocks/lfo.h"
#include "../blocks/modulated_delay.h"
#include "../blocks/stereo_output.h"

/* The modulation swings four times as far as a chorus. */
#define MD_DEPTH_SCALE 4

typedef struct {
	SS_InsertionProcessor base;
	uint8_t parameters[20];
	uint8_t param_max[20];
	int8_t control[2];
	SS_GSTapDelay delay_l, delay_r;
	SS_GSLfo lfo;
	SS_GSModulatedDelay mod_l, mod_r;
	SS_GSStereoOutput output;
	bool cross;
	double feedback;
} SS_ModDelayFX;

static const uint8_t MD_DEFAULTS[20] = {
	0x5a, 0x6c, 0x58, 0x01, 0x0c, 0x15, 0x5a, 0x7f, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x28, 0x40, 0x40, 0x00, 0x7f
};

static int md_controlled(const SS_ModDelayFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void md_update(SS_ModDelayFX *e) {
	const uint8_t *p = e->parameters;
	ss_gs_tap_delay_set_tap(&e->delay_l, 0, ss_efx_delay3(p[0]));
	ss_gs_tap_delay_set_tap(&e->delay_r, 0, ss_efx_delay3(p[1]));
	/* The feedback of this one is not control-scaled. */
	e->feedback = ss_efx_feedback_gain(p[2]);
	e->cross = p[3] == 1;
	ss_gs_lfo_set_rate(&e->lfo, ss_efx_rate1(md_controlled(e, 0, 4)));
	const double depth = MD_DEPTH_SCALE * ss_efx_modulation_depth(p[5]);
	ss_gs_mod_delay_set_depth(&e->mod_l, 0, depth);
	ss_gs_mod_delay_set_depth(&e->mod_r, 0, depth);
	ss_gs_mod_delay_set_phase(&e->mod_r, 0, ss_efx_chorus_phase(p[6]));
	const double damp = ss_efx_hf_damp(p[7]);
	ss_gs_tap_delay_set_hf_damp(&e->delay_l, damp);
	ss_gs_tap_delay_set_hf_damp(&e->delay_r, damp);
	ss_gs_stereo_output_set(&e->output, md_controlled(e, 1, 15), p[16], p[17],
		ss_efx_level_gain(p[19]) * SS_EFX_STAGE_GAIN);
}

static void md_clear(SS_ModDelayFX *e) {
	ss_gs_tap_delay_clear(&e->delay_l);
	ss_gs_tap_delay_clear(&e->delay_r);
	ss_gs_lfo_clear(&e->lfo);
	ss_gs_mod_delay_clear(&e->mod_l);
	ss_gs_mod_delay_clear(&e->mod_r);
	ss_gs_stereo_output_clear(&e->output);
}

static void md_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_ModDelayFX *e = (SS_ModDelayFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		const double l = iL[i];
		const double r = iR[i];
		if(e->cross) {
			/* The left echo reaches the right line two 32 kHz samples later,
			 * as in Stereo Delay; the right echo reaches the left line in the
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
		const double phase = ss_gs_lfo_process(&e->lfo);
		ss_gs_mod_delay_process(&e->mod_l, e->delay_l.output[0], phase);
		ss_gs_mod_delay_process(&e->mod_r, e->delay_r.output[0], phase);
		ss_gs_stereo_output_process(&e->output, l, e->mod_l.output[0],
			r, e->mod_r.output[0]);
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

static void md_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_ModDelayFX *e = (SS_ModDelayFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v > e->param_max[idx]) return;
	e->parameters[idx] = (uint8_t)v;
	md_update(e);
}

static void md_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_ModDelayFX *e = (SS_ModDelayFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	md_update(e);
}

static void md_reset(SS_InsertionProcessor *self) {
	SS_ModDelayFX *e = (SS_ModDelayFX *)self;
	memcpy(e->parameters, MD_DEFAULTS, sizeof(MD_DEFAULTS));
	md_clear(e);
	md_update(e);
}

static void md_free(SS_InsertionProcessor *self) {
	SS_ModDelayFX *e = (SS_ModDelayFX *)self;
	ss_gs_tap_delay_free(&e->delay_l);
	ss_gs_tap_delay_free(&e->delay_r);
	ss_gs_mod_delay_free(&e->mod_l);
	ss_gs_mod_delay_free(&e->mod_r);
	free(e);
}

SS_InsertionProcessor *ss_insertion_modulation_delay_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_ModDelayFX *e = (SS_ModDelayFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = md_process;
	e->base.set_parameter = md_set_param;
	e->base.set_control = md_set_control;
	e->base.reset = md_reset;
	e->base.free = md_free;
	memset(e->param_max, 0x7f, sizeof(e->param_max));
	/* The feedback mode is a two-way switch. */
	e->param_max[3] = 1;
	const double sr = (double)sample_rate;
	if(!ss_gs_tap_delay_init(&e->delay_l, sr, 1, 500.0)) {
		free(e);
		return NULL;
	}
	if(!ss_gs_tap_delay_init(&e->delay_r, sr, 1, 500.0)) {
		ss_gs_tap_delay_free(&e->delay_l);
		free(e);
		return NULL;
	}
	ss_gs_tap_delay_set_damp_taps(&e->delay_l, true);
	ss_gs_tap_delay_set_damp_taps(&e->delay_r, true);
	ss_gs_lfo_init(&e->lfo, sr);
	if(!ss_gs_mod_delay_init(&e->mod_l, sr, MD_DEPTH_SCALE * SS_EFX_SWING_MS, 1)) {
		ss_gs_tap_delay_free(&e->delay_l);
		ss_gs_tap_delay_free(&e->delay_r);
		free(e);
		return NULL;
	}
	if(!ss_gs_mod_delay_init(&e->mod_r, sr, MD_DEPTH_SCALE * SS_EFX_SWING_MS, 1)) {
		ss_gs_mod_delay_free(&e->mod_l);
		ss_gs_tap_delay_free(&e->delay_l);
		ss_gs_tap_delay_free(&e->delay_r);
		free(e);
		return NULL;
	}
	/* Each modulation line is fed by a line's read, so it has no DC blocker. */
	ss_gs_mod_delay_set_dc_blocker(&e->mod_l, false);
	ss_gs_mod_delay_set_dc_blocker(&e->mod_r, false);
	ss_gs_stereo_output_init(&e->output, sr);
	md_reset(&e->base);
	return &e->base;
}
