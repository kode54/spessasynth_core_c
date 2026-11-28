/*
 * modulation_series.c
 * Chorus -> Delay (0x0209), Flanger -> Delay (0x020a) and Chorus -> Flanger
 * (0x020b) — the Sound Canvas VA model.  Port of upstream
 * effects/gs/implementation/dsp/effects/{modulation_series,
 * modulation_to_delay,chorus_to_flanger}.ts: L+R -> chorus or flanger ->
 * balance, the two sides mixed again into the second stage, its balance, then
 * the 2-band EQ.  Parameters 1-5 are the first stage (pre delay, rate, depth,
 * feedback, balance), 6-10 the second, 17 low gain, 18 high gain, 20 level.
 * EFX control source 1 modulates the first balance (the flanger's feedback on
 * the SC-88Pro), source 2 the second.
 *
 * The shared stage reads the left input one 32 kHz sample late, so every mono
 * line is read one sample earlier for the left output than for the right one
 * (as in the tap delays).
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../blocks/mono_mix.h"
#include "../blocks/stereo_output.h"
#include "combination_stage.h"

typedef struct {
	SS_InsertionProcessor base;
	const uint8_t *defaults;
	uint8_t parameters[20];
	uint8_t param_max[20];
	int8_t control[2];
	SS_EFXMonoMix mix, second_mix;
	SS_CombStage *first, *second;
	SS_GSStereoOutput output;
	/* The flanger instead of the chorus in the first stage. */
	bool flanger;
	double first_dry, first_wet;
} SS_ModSeriesFX;

static const uint8_t CD_DEFAULTS[20] = {
	0x0a, 0x09, 0x78, 0x00, 0x40, 0x6f, 0x50, 0x7f, 0x00, 0x30,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x00, 0x7f
};
static const uint8_t FD_DEFAULTS[20] = {
	0x10, 0x0b, 0x18, 0x68, 0x40, 0x6f, 0x50, 0x7f, 0x00, 0x30,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x00, 0x7f
};
static const uint8_t CF_DEFAULTS[20] = {
	0x0a, 0x08, 0x78, 0x00, 0x40, 0x10, 0x0b, 0x18, 0x68, 0x40,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x00, 0x70
};

static int ms_controlled(const SS_ModSeriesFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void ms_update(SS_ModSeriesFX *e) {
	const uint8_t *p = e->parameters;
	/* On the SC-88Pro source 1 moves the flanger's feedback, as the SC-8850
	 * manual says (SC-VA moves its balance). */
	e->first->update(e->first, p, 0, ms_controlled(e, 0, 3));
	const int balance = e->flanger ? p[4] : ms_controlled(e, 0, 4);
	e->first_dry = ss_efx_balance_dry(balance);
	e->first_wet = ss_efx_balance_wet(balance);
	e->second->update(e->second, p, 5, p[8]);
	ss_gs_stereo_output_set(&e->output, ms_controlled(e, 1, 9), p[16], p[17],
		ss_efx_level_gain(p[19]) * SS_EFX_STAGE_GAIN);
}

static void ms_clear(SS_ModSeriesFX *e) {
	ss_efx_mono_mix_clear(&e->mix);
	e->first->clear(e->first);
	ss_efx_mono_mix_clear(&e->second_mix);
	e->second->clear(e->second);
	ss_gs_stereo_output_clear(&e->output);
}

static void ms_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_ModSeriesFX *e = (SS_ModSeriesFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		const double l = iL[i];
		const double r = iR[i];
		e->first->process(e->first,
			ss_efx_mono_mix_process(&e->mix, l, r) * SS_COMB_STAGE_MIX_GAIN);
		const double left = e->first_dry * l + e->first_wet * e->first->left;
		const double right = e->first_dry * r + e->first_wet * e->first->right;
		e->second->process(e->second,
			ss_efx_mono_mix_process(&e->second_mix, left, right) * SS_COMB_STAGE_MIX_GAIN);
		ss_gs_stereo_output_process(&e->output, left, e->second->left, right,
			e->second->right);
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

static void ms_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_ModSeriesFX *e = (SS_ModSeriesFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v > e->param_max[idx]) return;
	e->parameters[idx] = (uint8_t)v;
	ms_update(e);
}

static void ms_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_ModSeriesFX *e = (SS_ModSeriesFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	ms_update(e);
}

static void ms_reset(SS_InsertionProcessor *self) {
	SS_ModSeriesFX *e = (SS_ModSeriesFX *)self;
	memcpy(e->parameters, e->defaults, sizeof(e->parameters));
	ms_clear(e);
	ms_update(e);
}

static void ms_free(SS_InsertionProcessor *self) {
	SS_ModSeriesFX *e = (SS_ModSeriesFX *)self;
	ss_comb_stage_free(e->second);
	ss_comb_stage_free(e->first);
	ss_efx_mono_mix_free(&e->second_mix);
	ss_efx_mono_mix_free(&e->mix);
	free(e);
}

static SS_InsertionProcessor *mod_series_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size, const uint8_t *defaults, bool flanger, int second_kind) {
	(void)max_buf_size;
	SS_ModSeriesFX *e = (SS_ModSeriesFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = ms_process;
	e->base.set_parameter = ms_set_param;
	e->base.set_control = ms_set_control;
	e->base.reset = ms_reset;
	e->base.free = ms_free;
	e->defaults = defaults;
	e->flanger = flanger;
	memset(e->param_max, 0x7f, sizeof(e->param_max));
	const double sr = (double)sample_rate;
	e->first = ss_comb_stage_create(flanger ? SS_COMB_STAGE_FLANGER
		: SS_COMB_STAGE_CHORUS, sr, -1);
	if(!e->first) {
		free(e);
		return NULL;
	}
	e->second = ss_comb_stage_create(second_kind, sr, -1);
	if(!e->second) {
		ss_comb_stage_free(e->first);
		free(e);
		return NULL;
	}
	ss_efx_mono_mix_init(&e->mix, sr);
	ss_efx_mono_mix_init(&e->second_mix, sr);
	ss_gs_stereo_output_init(&e->output, sr);
	ms_reset(&e->base);
	return &e->base;
}

SS_InsertionProcessor *ss_insertion_chorus_delay_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	return mod_series_create(type, sample_rate, max_buf_size, CD_DEFAULTS, false,
		SS_COMB_STAGE_DELAY);
}

SS_InsertionProcessor *ss_insertion_flanger_delay_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	return mod_series_create(type, sample_rate, max_buf_size, FD_DEFAULTS, true,
		SS_COMB_STAGE_DELAY);
}

SS_InsertionProcessor *ss_insertion_chorus_flanger_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	/* The flanger runs on its own line, as on the SC-88Pro (SC-VA's flanger
	 * reads the chorus line and its feedback does nothing). */
	return mod_series_create(type, sample_rate, max_buf_size, CF_DEFAULTS, false,
		SS_COMB_STAGE_FLANGER);
}
