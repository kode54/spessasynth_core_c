/**
 * clean_guitar_multi.c
 * Clean GTR Multi 1 (0x0403) and Clean GTR Multi 2 (0x0404) — the Sound
 * Canvas VA models. Port of upstream
 * effects/gs/implementation/dsp/effects/clean_guitar_multi.ts:
 *
 * 0x0403: `L+R -> compressor -> 3-band EQ -> chorus/flanger -> delay`.
 * Parameters: 1-4 compressor sustain, attack (the manuals swap these two
 * names), level and switch, 5 low gain, 6-8 mid frequency, Q and gain,
 * 9 high gain, 10 chorus or flanger, 11 rate (Rate2 column), 12 depth,
 * 13 flanger feedback, 14 chorus level, 15 delay time (Dly4 column),
 * 16 feedback, 17 HF damp, 18 delay level, 20 level. EFX control source 1
 * moves the chorus level, source 2 the delay level.
 *
 * 0x0404: `L+R -> wah -> 3-band EQ -> chorus/flanger -> delay`. The wah is
 * the Auto Wah's without the envelope follower, its LFO raises the cutoff
 * (polarity up). Parameters: 1 wah filter type (LPF, BPF), 2 manual, 3 peak,
 * 4 rate (Rate1 column), 5 depth, 6 wah switch (SC-VA's code calls it the EQ
 * switch, but it bypasses the wah), 7 low gain, 8-10 mid frequency, Q and
 * gain, 11 high gain, 12 chorus or flanger, 13 rate (Rate2 column),
 * 14 depth, 15 flanger feedback, 16 chorus level, 17 delay time (Dly4
 * column), 18 feedback, 19 delay level, 20 level. Source 1 moves the wah
 * manual, source 2 the delay level.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "../blocks/first_order_filter.h"
#include "../blocks/wah.h"
#include "multi_effect.h"

/* Clean GTR Multi 2's chain input, only the mono mix's 127/128. Its chain is
 * linear (no compressor), so the whole output stage goes on the level
 * (STAGE_GAIN) instead of being split around the chain like Clean GTR Multi
 * 1's. */
#define LINEAR_INPUT (127.0 / 128.0)

/* ── Clean GTR Multi 1: compressor, EQ, chorus/flanger, delay ─────────── */

typedef struct {
	SS_GSMultiFX base;
	SS_EFXMultiCompressor compressor;
	SS_EFXMultiEQ eq;
	SS_EFXMultiModulation modulation;
	SS_EFXMultiDelay delay;
} SS_CleanGuitar1FX;

static const uint8_t CLEAN_GTR_1_DEFAULTS[20] = {
	0x32, 0x7f, 0x4b, 0x01, 0x4c, 0x00, 0x02, 0x45, 0x34, 0x00,
	0x08, 0x28, 0x4f, 0x64, 0x18, 0x28, 0x7f, 0x1e, 0x00, 0x5f
};

/* The compressor switch, the mid Q and the chorus switch are limited. */
static const uint8_t CLEAN_GTR_1_LIMITS[20] = {
	127, 127, 127, 1, 127, 127, 4, 127, 127, 1,
	127, 127, 127, 127, 127, 127, 127, 127, 127, 127
};

static void cg1_clear(SS_CleanGuitar1FX *e) {
	ss_efx_mono_mix_clear(&e->base.mix);
	ss_efx_lag_clear(&e->base.lag);
	ss_efx_multi_compressor_clear(&e->compressor);
	ss_efx_multi_eq_clear(&e->eq);
	ss_efx_multi_modulation_clear(&e->modulation);
	ss_efx_multi_delay_clear(&e->delay);
}

static void cg1_update(SS_CleanGuitar1FX *e) {
	const uint8_t *p = e->base.parameters;
	ss_efx_multi_compressor_update(&e->compressor, p);
	ss_efx_multi_eq_set_shelves(&e->eq, p[4], p[8]);
	ss_efx_multi_eq_set_mid(&e->eq, p[5], p[6], p[7]);
	ss_efx_multi_modulation_update(&e->modulation, p[9] == 1, p[10], p[11], p[12],
		ss_efx_multi_controlled(&e->base, 0, 13));
	ss_efx_multi_delay_update(&e->delay, p[14], p[15],
		ss_efx_multi_controlled(&e->base, 1, 17), p[16]);
	e->base.gain = ss_efx_level_gain(p[19]) * SS_EFX_STAGE_OUTPUT;
}

static void cg1_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_CleanGuitar1FX *e = (SS_CleanGuitar1FX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		const double x = ss_efx_mono_mix_process(&e->base.mix, iL[i], iR[i]) * SS_EFX_MONO_INPUT;
		ss_efx_multi_modulation_process(&e->modulation,
			ss_efx_multi_eq_process(&e->eq,
				ss_efx_multi_compressor_process(&e->compressor, x)));
		ss_efx_multi_delay_process(&e->delay, e->modulation.left, e->modulation.right);
		const double ol = e->delay.left * e->base.gain;
		const double or_ = ss_efx_lag_process(&e->base.lag, e->delay.right * e->base.gain);
		oL[start + i] = (float)ol;
		oR[start + i] = (float)or_;
		const double mono = (ol + or_) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void cg1_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_CleanGuitar1FX *e = (SS_CleanGuitar1FX *)self;
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v > CLEAN_GTR_1_LIMITS[idx]) return;
	e->base.parameters[idx] = (uint8_t)v;
	cg1_update(e);
}

static void cg1_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_CleanGuitar1FX *e = (SS_CleanGuitar1FX *)self;
	ss_efx_multi_set_control(&e->base, offset1, offset2);
	cg1_update(e);
}

static void cg1_reset(SS_InsertionProcessor *self) {
	SS_CleanGuitar1FX *e = (SS_CleanGuitar1FX *)self;
	memcpy(e->base.parameters, CLEAN_GTR_1_DEFAULTS, 20);
	cg1_clear(e);
	cg1_update(e);
}

static void cg1_free(SS_InsertionProcessor *self) {
	SS_CleanGuitar1FX *e = (SS_CleanGuitar1FX *)self;
	ss_efx_multi_modulation_free(&e->modulation);
	ss_efx_multi_delay_free(&e->delay);
	ss_efx_multi_free(&e->base);
	free(e);
}

SS_InsertionProcessor *ss_insertion_clean_guitar_multi_1_create(uint32_t type,
	uint32_t sample_rate, uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_CleanGuitar1FX *e = (SS_CleanGuitar1FX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	const double sr = (double)sample_rate;
	ss_efx_multi_init(&e->base, type, sr, CLEAN_GTR_1_DEFAULTS);
	e->base.base.process = cg1_process;
	e->base.base.set_parameter = cg1_set_param;
	e->base.base.set_control = cg1_set_control;
	e->base.base.reset = cg1_reset;
	e->base.base.free = cg1_free;
	ss_efx_multi_compressor_init(&e->compressor, sr, 0.001);
	ss_efx_multi_eq_init(&e->eq, sr);
	ss_efx_multi_modulation_init(&e->modulation, sr);
	ss_efx_multi_delay_init(&e->delay, sr);
	e->base.base.reset(&e->base.base);
	return &e->base.base;
}

/* ── Clean GTR Multi 2: DC blocker, wah, EQ, chorus/flanger, delay ────── */

typedef struct {
	SS_GSMultiFX base;
	/* Unlike the Auto Wah's, the wah's input runs through a DC blocker. */
	SS_GSFirstOrder dcBlocker;
	SS_EFXWah wah;
	SS_EFXMultiEQ eq;
	SS_EFXMultiModulation modulation;
	SS_EFXMultiDelay delay;
	bool wahOn;
} SS_CleanGuitar2FX;

static const uint8_t CLEAN_GTR_2_DEFAULTS[20] = {
	0x01, 0x37, 0x28, 0x1d, 0x50, 0x01, 0x4c, 0x48, 0x00, 0x40,
	0x40, 0x00, 0x08, 0x14, 0x66, 0x64, 0x06, 0x0f, 0x50, 0x4c
};

static const uint8_t CLEAN_GTR_2_LIMITS[20] = {
	1, 127, 127, 127, 127, 1, 127, 127, 4, 127,
	127, 1, 127, 127, 127, 127, 127, 127, 127, 127
};

static void cg2_clear(SS_CleanGuitar2FX *e) {
	ss_efx_mono_mix_clear(&e->base.mix);
	ss_efx_lag_clear(&e->base.lag);
	ss_gs_fo_clear(&e->dcBlocker);
	ss_efx_wah_clear(&e->wah);
	ss_efx_multi_eq_clear(&e->eq);
	ss_efx_multi_modulation_clear(&e->modulation);
	ss_efx_multi_delay_clear(&e->delay);
}

static void cg2_update(SS_CleanGuitar2FX *e) {
	const uint8_t *p = e->base.parameters;
	SS_EFXWah *wah = &e->wah;
	ss_efx_wah_set_filter_type(wah, p[0] == 1);
	ss_efx_wah_set_peak(wah, p[2]);
	ss_efx_wah_set_manual(wah, ss_efx_level_gain(ss_efx_multi_controlled(&e->base, 0, 1)));
	ss_efx_wah_set_rate(wah, ss_efx_rate1(p[3]));
	/* The depth word is the chorus swing in ms over 16. */
	ss_efx_wah_set_depth(wah, ss_efx_modulation_depth(p[4]) / 16);
	e->wahOn = p[5] == 1;
	ss_efx_multi_eq_set_shelves(&e->eq, p[6], p[10]);
	ss_efx_multi_eq_set_mid(&e->eq, p[7], p[8], p[9]);
	ss_efx_multi_modulation_update(&e->modulation, p[11] == 1, p[12], p[13], p[14], p[15]);
	ss_efx_multi_delay_update(&e->delay, p[16], p[17],
		ss_efx_multi_controlled(&e->base, 1, 18), 127);
	e->base.gain = ss_efx_level_gain(p[19]) * SS_EFX_STAGE_GAIN;
}

static void cg2_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_CleanGuitar2FX *e = (SS_CleanGuitar2FX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		double x = ss_efx_mono_mix_process(&e->base.mix, iL[i], iR[i]) * LINEAR_INPUT;
		/* The wah runs when it is switched off too. */
		const double wah = SS_EFX_MULTI_WAH_GAIN *
			ss_efx_wah_process(&e->wah, ss_gs_fo_process(&e->dcBlocker, (float)x));
		if(e->wahOn) x = wah;
		ss_efx_multi_modulation_process(&e->modulation, ss_efx_multi_eq_process(&e->eq, x));
		ss_efx_multi_delay_process(&e->delay, e->modulation.left, e->modulation.right);
		const double ol = e->delay.left * e->base.gain;
		const double or_ = ss_efx_lag_process(&e->base.lag, e->delay.right * e->base.gain);
		oL[start + i] = (float)ol;
		oR[start + i] = (float)or_;
		const double mono = (ol + or_) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void cg2_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_CleanGuitar2FX *e = (SS_CleanGuitar2FX *)self;
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v > CLEAN_GTR_2_LIMITS[idx]) return;
	e->base.parameters[idx] = (uint8_t)v;
	cg2_update(e);
}

static void cg2_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_CleanGuitar2FX *e = (SS_CleanGuitar2FX *)self;
	ss_efx_multi_set_control(&e->base, offset1, offset2);
	cg2_update(e);
}

static void cg2_reset(SS_InsertionProcessor *self) {
	SS_CleanGuitar2FX *e = (SS_CleanGuitar2FX *)self;
	memcpy(e->base.parameters, CLEAN_GTR_2_DEFAULTS, 20);
	cg2_clear(e);
	cg2_update(e);
}

static void cg2_free(SS_InsertionProcessor *self) {
	SS_CleanGuitar2FX *e = (SS_CleanGuitar2FX *)self;
	ss_efx_multi_modulation_free(&e->modulation);
	ss_efx_multi_delay_free(&e->delay);
	ss_efx_multi_free(&e->base);
	free(e);
}

SS_InsertionProcessor *ss_insertion_clean_guitar_multi_2_create(uint32_t type,
	uint32_t sample_rate, uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_CleanGuitar2FX *e = (SS_CleanGuitar2FX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	const double sr = (double)sample_rate;
	ss_efx_multi_init(&e->base, type, sr, CLEAN_GTR_2_DEFAULTS);
	e->base.base.process = cg2_process;
	e->base.base.set_parameter = cg2_set_param;
	e->base.base.set_control = cg2_set_control;
	e->base.base.reset = cg2_reset;
	e->base.base.free = cg2_free;
	ss_gs_fo_init(&e->dcBlocker, sr);
	ss_gs_fo_highpass(&e->dcBlocker, SS_GS_DC_BLOCKER_HZ);
	ss_efx_wah_init(&e->wah, sr);
	ss_efx_wah_set_envelope(&e->wah, false);
	ss_efx_wah_set_polarity(&e->wah, true);
	ss_efx_multi_eq_init(&e->eq, sr);
	ss_efx_multi_modulation_init(&e->modulation, sr);
	ss_efx_multi_delay_init(&e->delay, sr);
	e->base.base.reset(&e->base.base);
	return &e->base.base;
}
