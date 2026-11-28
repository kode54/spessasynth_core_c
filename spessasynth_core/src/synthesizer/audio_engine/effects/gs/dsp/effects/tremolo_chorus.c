/**
 * tremolo_chorus.c
 * Tremolo Chorus (0x0141) — the Sound Canvas VA model. Port of upstream
 * effects/gs/implementation/dsp/effects/tremolo_chorus.ts: a cascaded
 * chorus, then a tremolo.  Taps 1 and 2 read the mono line half a cycle
 * apart; tap 1 with the left input feeds a second line and tap 2 with the
 * right input a third, whose reads (90 and 270 degrees) are taps 3 and 4.
 * The left side is 2 x tap 1 + tap 3, the right 2 x tap 2 + tap 4, each
 * through its tremolo (the triangle, the right one offset by the tremolo
 * phase).  The first taps count twice on the SC-88Pro too.  The left chain
 * runs one 32 kHz sample before the right one.  Parameters: 1 pre delay,
 * 2 chorus rate (Rate1 column), 3 chorus depth, 4 tremolo phase,
 * 5 tremolo rate (Rate1 column), 6 tremolo depth, 16 balance, 17 low gain,
 * 18 high gain, 20 level.  EFX control source 1 modulates the tremolo rate,
 * source 2 the balance.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "../blocks/lfo.h"
#include "../blocks/mono_mix.h"
#include "../blocks/modulated_delay.h"
#include "../blocks/stereo_output.h"
#include "../blocks/tremolo.h"

typedef struct {
	SS_InsertionProcessor base;
	uint8_t parameters[20];
	uint8_t param_max[20];
	uint8_t param_min[20];
	int8_t control[2];
	SS_EFXMonoMix mix;
	SS_GSLfo chorus_lfo;
	SS_GSLfo tremolo_lfo;
	/* Taps 1 (the left chain's) and 2. */
	SS_GSModulatedDelay line1;
	/* Tap 3. */
	SS_GSModulatedDelay line2;
	/* Tap 4. */
	SS_GSModulatedDelay line3;
	SS_GSStereoOutput output;
	double tremolo_offset, tremolo_depth, tremolo_rest;
} SS_TremoloChorusFX;

static const uint8_t TC_DEFAULTS[20] = {
	0x10, 0x08, 0x28, 0x28, 0x3c, 0x60, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x7f, 0x40, 0x40, 0x00, 0x7f
};

static int tc_controlled(const SS_TremoloChorusFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void tc_update(SS_TremoloChorusFX *e) {
	const uint8_t *p = e->parameters;
	ss_gs_lfo_set_rate(&e->chorus_lfo, ss_efx_rate1(p[1]));
	const double pre = ss_efx_pre_delay(p[0]);
	const double swing = ss_efx_modulation_depth(p[2]);
	/* The left chain's tap is one 32 kHz sample earlier. */
	ss_gs_mod_delay_set_pre_delay(&e->line1, 0, pre - SS_EFX_STEP_MS);
	ss_gs_mod_delay_set_pre_delay(&e->line1, 1, pre);
	ss_gs_mod_delay_set_depth(&e->line1, 0, swing);
	ss_gs_mod_delay_set_depth(&e->line1, 1, swing);
	ss_gs_mod_delay_set_depth(&e->line2, 0, swing);
	ss_gs_mod_delay_set_depth(&e->line3, 0, swing);
	ss_gs_lfo_set_rate(&e->tremolo_lfo, ss_efx_rate1(tc_controlled(e, 0, 4)));
	e->tremolo_offset = ss_efx_chorus_phase(p[3]) / 180.0;
	e->tremolo_depth = ss_efx_level_gain(p[5]);
	e->tremolo_rest = ss_efx_tremolo_rest(e->tremolo_depth);
	ss_gs_stereo_output_set(&e->output, tc_controlled(e, 1, 15), p[16], p[17],
		ss_efx_level_gain(p[19]) * SS_EFX_STAGE_GAIN);
}

static void tc_clear(SS_TremoloChorusFX *e) {
	ss_efx_mono_mix_clear(&e->mix);
	ss_gs_lfo_clear(&e->chorus_lfo);
	ss_gs_lfo_clear(&e->tremolo_lfo);
	ss_gs_mod_delay_clear(&e->line1);
	ss_gs_mod_delay_clear(&e->line2);
	ss_gs_mod_delay_clear(&e->line3);
	ss_gs_stereo_output_clear(&e->output);
}

static void tc_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_TremoloChorusFX *e = (SS_TremoloChorusFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		const double l = iL[i];
		const double r = iR[i];
		const double phase = ss_gs_lfo_process(&e->chorus_lfo);
		const double mono = ss_efx_mono_mix_process(&e->mix, l, r) * SS_EFX_LINE_INPUT;
		ss_gs_mod_delay_process(&e->line1, mono, phase);
		const double tap1 = e->line1.output[0];
		const double tap2 = e->line1.output[1];
		ss_gs_mod_delay_process(&e->line2, 0.25 * (tap1 + l), phase);
		ss_gs_mod_delay_process(&e->line3, 0.25 * (tap2 + r), phase);
		const double trem = ss_gs_lfo_process(&e->tremolo_lfo);
		double right = trem + e->tremolo_offset;
		if(right >= 1) right -= 2;
		const double gain_l = e->tremolo_depth * fabs(trem) + e->tremolo_rest;
		const double gain_r = e->tremolo_depth * fabs(right) + e->tremolo_rest;
		ss_gs_stereo_output_process(&e->output, l,
			gain_l * (2.0 * tap1 + e->line2.output[0]),
			r, gain_r * (2.0 * tap2 + e->line3.output[0]));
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

static void tc_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_TremoloChorusFX *e = (SS_TremoloChorusFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v < e->param_min[idx] || v > e->param_max[idx]) return;
	e->parameters[idx] = (uint8_t)v;
	tc_update(e);
}

static void tc_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_TremoloChorusFX *e = (SS_TremoloChorusFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	tc_update(e);
}

static void tc_reset(SS_InsertionProcessor *self) {
	SS_TremoloChorusFX *e = (SS_TremoloChorusFX *)self;
	memcpy(e->parameters, TC_DEFAULTS, sizeof(TC_DEFAULTS));
	tc_clear(e);
	tc_update(e);
}

static void tc_free(SS_InsertionProcessor *self) {
	SS_TremoloChorusFX *e = (SS_TremoloChorusFX *)self;
	ss_efx_mono_mix_free(&e->mix);
	ss_gs_mod_delay_free(&e->line1);
	ss_gs_mod_delay_free(&e->line2);
	ss_gs_mod_delay_free(&e->line3);
	free(e);
}

SS_InsertionProcessor *ss_insertion_tremolo_chorus_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_TremoloChorusFX *e = (SS_TremoloChorusFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = tc_process;
	e->base.set_parameter = tc_set_param;
	e->base.set_control = tc_set_control;
	e->base.reset = tc_reset;
	e->base.free = tc_free;
	memset(e->param_max, 0x7f, sizeof(e->param_max));
	memset(e->param_min, 0, sizeof(e->param_min));
	const double sr = (double)sample_rate;
	ss_efx_mono_mix_init(&e->mix, sr);
	ss_gs_lfo_init(&e->chorus_lfo, sr);
	ss_gs_lfo_init(&e->tremolo_lfo, sr);
	if(!ss_gs_mod_delay_init(&e->line1, sr, 100.0 + SS_EFX_SWING_MS, 2)) {
		ss_efx_mono_mix_free(&e->mix);
		free(e);
		return NULL;
	}
	if(!ss_gs_mod_delay_init(&e->line2, sr, SS_EFX_SWING_MS, 1)) {
		ss_gs_mod_delay_free(&e->line1);
		ss_efx_mono_mix_free(&e->mix);
		free(e);
		return NULL;
	}
	if(!ss_gs_mod_delay_init(&e->line3, sr, SS_EFX_SWING_MS, 1)) {
		ss_gs_mod_delay_free(&e->line1);
		ss_gs_mod_delay_free(&e->line2);
		ss_efx_mono_mix_free(&e->mix);
		free(e);
		return NULL;
	}
	ss_gs_mod_delay_set_phase(&e->line1, 1, 180.0);
	/* A cascaded line fed by another line's read has no DC blocker of its own. */
	ss_gs_mod_delay_set_dc_blocker(&e->line2, false);
	ss_gs_mod_delay_set_phase(&e->line2, 0, 90.0);
	ss_gs_mod_delay_set_dc_blocker(&e->line3, false);
	ss_gs_mod_delay_set_phase(&e->line3, 0, 270.0);
	ss_gs_stereo_output_init(&e->output, sr);
	tc_reset(&e->base);
	return &e->base;
}
