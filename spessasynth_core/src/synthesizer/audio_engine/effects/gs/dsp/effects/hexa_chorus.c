/**
 * hexa_chorus.c
 * Hexa Chorus (0x0140) — the Sound Canvas VA model. Port of upstream
 * effects/gs/implementation/dsp/effects/hexa_chorus.ts: six chorus taps of a
 * mono line, one LFO, the taps 60 degrees apart.  Reads 0-5 feed the left
 * output (each one 32 kHz sample before its pair), 6-11 the right; the
 * deviation parameters spread the taps' pre delays, depths and pans, whose
 * pair adds up to a quarter.  Parameters: 1 pre delay, 2 rate (Rate1 column),
 * 3 depth, 4 pre delay deviation (0-20 ms), 5 depth deviation (44-84, i.e.
 * -20 to +20), 6 pan deviation (0-20), 16 balance, 17 low gain, 18 high gain,
 * 20 level.  EFX control source 1 modulates the rate, source 2 the balance.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "../blocks/lfo.h"
#include "../blocks/mono_mix.h"
#include "../blocks/modulated_delay.h"
#include "../blocks/stereo_output.h"

#define HEXA_TAPS 6

/* The pan of one deviation step: a word of 136 over 2^15, so the outer taps
 * reach 0.249 at a pan deviation of 20. */
#define HEXA_PAN_STEP (136.0 / 32768.0)

/* The pan spread of each tap, in steps of the pan deviation (the left side,
 * the right is the mirror image). */
static const int HEXA_SPREAD[HEXA_TAPS] = { 3, 2, 1, -1, -2, -3 };

typedef struct {
	SS_InsertionProcessor base;
	uint8_t parameters[20];
	uint8_t param_max[20];
	uint8_t param_min[20];
	int8_t control[2];
	SS_EFXMonoMix mix;
	SS_GSLfo lfo;
	/* Reads 0-5 are the taps of the left output, 6-11 the same taps of the
	 * right one. */
	SS_GSModulatedDelay delay;
	SS_GSStereoOutput output;
	double pans_l[HEXA_TAPS], pans_r[HEXA_TAPS];
} SS_HexaChorusFX;

static const uint8_t HC_DEFAULTS[20] = {
	0x18, 0x08, 0x7f, 0x05, 0x42, 0x10, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x40, 0x00, 0x70
};

static int hc_controlled(const SS_HexaChorusFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void hc_update(SS_HexaChorusFX *e) {
	const uint8_t *p = e->parameters;
	ss_gs_lfo_set_rate(&e->lfo, ss_efx_rate1(hc_controlled(e, 0, 1)));
	for(int tap = 0; tap < HEXA_TAPS; tap++) {
		const double pre = ss_efx_pre_delay(p[0]) + tap * p[3];
		int depth = p[2] + tap * ((int)p[4] - 64);
		if(depth < 0) depth = 0;
		if(depth > 127) depth = 127;
		const double swing = ss_efx_modulation_depth(depth);
		/* The left output's read is one 32 kHz sample earlier. */
		ss_gs_mod_delay_set_pre_delay(&e->delay, tap, pre - SS_EFX_STEP_MS);
		ss_gs_mod_delay_set_pre_delay(&e->delay, tap + HEXA_TAPS, pre);
		ss_gs_mod_delay_set_depth(&e->delay, tap, swing);
		ss_gs_mod_delay_set_depth(&e->delay, tap + HEXA_TAPS, swing);
		/* Each tap's pans add up to 0.5. */
		const double pan = p[5] * HEXA_SPREAD[tap] * HEXA_PAN_STEP;
		e->pans_l[tap] = 0.25 + pan;
		e->pans_r[tap] = 0.25 - pan;
	}
	ss_gs_stereo_output_set(&e->output, hc_controlled(e, 1, 15), p[16], p[17],
		ss_efx_level_gain(p[19]) * SS_EFX_STAGE_GAIN);
}

static void hc_clear(SS_HexaChorusFX *e) {
	ss_efx_mono_mix_clear(&e->mix);
	ss_gs_lfo_clear(&e->lfo);
	ss_gs_mod_delay_clear(&e->delay);
	ss_gs_stereo_output_clear(&e->output);
}

static void hc_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_HexaChorusFX *e = (SS_HexaChorusFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		const double l = iL[i];
		const double r = iR[i];
		const double mono = ss_efx_mono_mix_process(&e->mix, l, r) * SS_EFX_LINE_INPUT;
		ss_gs_mod_delay_process(&e->delay, mono, ss_gs_lfo_process(&e->lfo));
		double wet_l = 0, wet_r = 0;
		for(int tap = 0; tap < HEXA_TAPS; tap++) {
			wet_l += e->pans_l[tap] * e->delay.output[tap];
			wet_r += e->pans_r[tap] * e->delay.output[tap + HEXA_TAPS];
		}
		ss_gs_stereo_output_process(&e->output, l, wet_l, r, wet_r);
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

static void hc_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_HexaChorusFX *e = (SS_HexaChorusFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v < e->param_min[idx] || v > e->param_max[idx]) return;
	e->parameters[idx] = (uint8_t)v;
	hc_update(e);
}

static void hc_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_HexaChorusFX *e = (SS_HexaChorusFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	hc_update(e);
}

static void hc_reset(SS_InsertionProcessor *self) {
	SS_HexaChorusFX *e = (SS_HexaChorusFX *)self;
	memcpy(e->parameters, HC_DEFAULTS, sizeof(HC_DEFAULTS));
	hc_clear(e);
	hc_update(e);
}

static void hc_free(SS_InsertionProcessor *self) {
	SS_HexaChorusFX *e = (SS_HexaChorusFX *)self;
	ss_efx_mono_mix_free(&e->mix);
	ss_gs_mod_delay_free(&e->delay);
	free(e);
}

SS_InsertionProcessor *ss_insertion_hexa_chorus_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_HexaChorusFX *e = (SS_HexaChorusFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = hc_process;
	e->base.set_parameter = hc_set_param;
	e->base.set_control = hc_set_control;
	e->base.reset = hc_reset;
	e->base.free = hc_free;
	memset(e->param_max, 0x7f, sizeof(e->param_max));
	memset(e->param_min, 0, sizeof(e->param_min));
	e->param_max[3] = 20;
	/* The depth deviation is -20 to +20 (44-84). */
	e->param_max[4] = 84;
	e->param_min[4] = 44;
	e->param_max[5] = 20;
	const double sr = (double)sample_rate;
	ss_efx_mono_mix_init(&e->mix, sr);
	ss_gs_lfo_init(&e->lfo, sr);
	/* 100 ms of pre delay plus 5 x 20 ms of deviation. */
	if(!ss_gs_mod_delay_init(&e->delay, sr, 200.0 + SS_EFX_SWING_MS, 2 * HEXA_TAPS)) {
		ss_efx_mono_mix_free(&e->mix);
		free(e);
		return NULL;
	}
	for(int tap = 0; tap < HEXA_TAPS; tap++) {
		ss_gs_mod_delay_set_phase(&e->delay, tap, tap * 60.0);
		ss_gs_mod_delay_set_phase(&e->delay, tap + HEXA_TAPS, tap * 60.0);
	}
	ss_gs_stereo_output_init(&e->output, sr);
	hc_reset(&e->base);
	return &e->base;
}
