/*
 * modulation_parallel.c
 * Chorus / Delay, Flanger / Delay and Chorus / Flanger (0x1100-0x1102) — the
 * Sound Canvas VA model.  Port of upstream
 * effects/gs/implementation/dsp/effects/{parallel_effect,modulation_parallel,
 * modulation_parallel_delay,chorus_parallel_flanger}.ts: the left input runs
 * through a chorus or flanger that mixes two reads 180 degrees apart, the
 * right input through the second effect, each with its balance (5, 10), level
 * (17, 19) and pan (16, 18), then the output level (20).  Parameters 1-5 are
 * the first effect's, 6-10 the second's; EFX control source 1 modulates the
 * first balance and source 2 the second one.  No EQ.
 *
 * The first effect's line is not skewed: one pair of reads 180 degrees apart
 * feeds both of its sides.  The second effect reads one 32 kHz sample late
 * for the right output, and the first one reaches the left output a sample
 * late and the right one two (GSParallelEffect's OutputLags).
 */

#include "../insertion_internal.h"
#include "../conversion.h"
#include "../glue.h"
#include "../blocks/output_lag.h"
#include "combination_stage.h"

typedef struct {
	SS_InsertionProcessor base;
	const uint8_t *defaults;
	uint8_t parameters[20];
	int8_t control[2];
	SS_CombStage *first, *second;
	SS_EFXOutputLag first_lag_l, first_lag_r, second_lag;
	/* Each effect's balance into its own dry and wet gains. */
	double first_dry, first_wet, dry, wet;
	/* Effect 1's share of the outputs of this sample, effect 2's pans. */
	double left, right, gain_l, gain_r;
	double first_l, first_r;
} SS_ModParallelFX;

/* Chorus / Delay (`11 00`): the chorus on the left input, a delay with the HF
 * damp in its loop on the right one. */
static const uint8_t MP_CHORUS_DELAY_DEFAULTS[20] = {
	0x0a, 0x08, 0x78, 0x00, 0x40, 0x6f, 0x50, 0x7f, 0x00, 0x28,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7f, 0x7f, 0x7f, 0x60
};
/* Flanger / Delay (`11 01`): the flanger on the left input, the same delay on
 * the right one. */
static const uint8_t MP_FLANGER_DELAY_DEFAULTS[20] = {
	0x10, 0x0b, 0x18, 0x68, 0x40, 0x6f, 0x50, 0x7f, 0x00, 0x30,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7f, 0x7f, 0x7f, 0x60
};
/* Chorus / Flanger (`11 02`): the chorus on the left input, a flanger on its
 * own line on the right one (as on the SC-88Pro; SC-VA's flanger reads the
 * chorus line and its feedback does nothing). */
static const uint8_t MP_CHORUS_FLANGER_DEFAULTS[20] = {
	0x10, 0x08, 0x78, 0x00, 0x40, 0x10, 0x0b, 0x18, 0x68, 0x40,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7f, 0x7f, 0x7f, 0x58
};

typedef struct {
	uint32_t type;
	const uint8_t *defaults;
	bool flanger;
	int second_kind;
} MP_Entry;

static const MP_Entry MP_TYPES[] = {
	{ 0x1100, MP_CHORUS_DELAY_DEFAULTS, false, SS_COMB_STAGE_DELAY },
	{ 0x1101, MP_FLANGER_DELAY_DEFAULTS, true, SS_COMB_STAGE_DELAY },
	{ 0x1102, MP_CHORUS_FLANGER_DEFAULTS, false, SS_COMB_STAGE_FLANGER }
};

static const MP_Entry *mp_entry(uint32_t type) {
	for(size_t i = 0; i < sizeof(MP_TYPES) / sizeof(MP_TYPES[0]); i++) {
		if(MP_TYPES[i].type == type) return &MP_TYPES[i];
	}
	return NULL;
}

static int mp_controlled(const SS_ModParallelFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void mp_update(SS_ModParallelFX *e) {
	const uint8_t *p = e->parameters;
	SS_CombStage *first = e->first, *second = e->second;
	/* The first stage's feedback parameter (4), which the chorus ignores. */
	first->update(first, p, 0, p[3]);
	const int first_balance = mp_controlled(e, 0, 4);
	e->first_dry = ss_efx_balance_dry(first_balance);
	e->first_wet = ss_efx_balance_wet(first_balance);
	second->update(second, p, 5, p[8]);
	const int second_balance = mp_controlled(e, 1, 9);
	e->dry = ss_efx_balance_dry(second_balance);
	e->wet = ss_efx_balance_wet(second_balance);
	/* Both sides go through the shared output stage. */
	const double gain = ss_efx_level_gain(p[19]) * SS_EFX_STAGE_GAIN;
	e->first_l = ss_efx_pan_left(p[15]) * ss_efx_level_gain(p[16]) * gain;
	e->first_r = ss_efx_pan_right(p[15]) * ss_efx_level_gain(p[16]) * gain;
	e->gain_l = ss_efx_pan_left(p[17]) * ss_efx_level_gain(p[18]) * gain;
	e->gain_r = ss_efx_pan_right(p[17]) * ss_efx_level_gain(p[18]) * gain;
}

static void mp_clear(SS_ModParallelFX *e) {
	ss_efx_lag_clear(&e->first_lag_l);
	ss_efx_lag_clear(&e->first_lag_r);
	ss_efx_lag_clear(&e->second_lag);
	e->first->clear(e->first);
	e->second->clear(e->second);
}

static void mp_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_ModParallelFX *e = (SS_ModParallelFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	const double gain_l = e->gain_l, gain_r = e->gain_r;
	const double dry = e->dry, wet = e->wet;
	const double first_dry = e->first_dry, first_wet = e->first_wet;
	SS_CombStage *first = e->first, *second = e->second;
	for(int i = 0; i < n; i++) {
		const double l = iL[i], r = iR[i];
		second->process(second, r * SS_EFX_LINE_INPUT);
		first->process(first, l * SS_EFX_LINE_INPUT);
		/* Effect 1's dry signal joins its line's output before the pans. */
		const double y = first_dry * l + first_wet * first->left;
		const double fl = e->first_l * ss_efx_lag_process(&e->first_lag_l, y);
		const double fr = e->first_r * ss_efx_lag_process(&e->first_lag_r, y);
		const double dr = dry * r;
		const double ol = fl + gain_l * (dr + wet * second->left);
		const double or = fr + gain_r
			* (ss_efx_lag_process(&e->second_lag, dr) + wet * second->right);
		oL[start + i] = (float)((double)oL[start + i] + ol);
		oR[start + i] = (float)((double)oR[start + i] + or);
		const double mono = (ol + or) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void mp_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_ModParallelFX *e = (SS_ModParallelFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0.  None of these programs limits a
	 * parameter. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v > 127) return;
	e->parameters[idx] = (uint8_t)v;
	mp_update(e);
}

static void mp_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_ModParallelFX *e = (SS_ModParallelFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	mp_update(e);
}

static void mp_reset(SS_InsertionProcessor *self) {
	SS_ModParallelFX *e = (SS_ModParallelFX *)self;
	memcpy(e->parameters, e->defaults, sizeof(e->parameters));
	mp_clear(e);
	mp_update(e);
}

static void mp_free(SS_InsertionProcessor *self) {
	SS_ModParallelFX *e = (SS_ModParallelFX *)self;
	ss_comb_stage_free(e->first);
	ss_comb_stage_free(e->second);
	ss_efx_lag_free(&e->first_lag_l);
	ss_efx_lag_free(&e->first_lag_r);
	ss_efx_lag_free(&e->second_lag);
	free(e);
}

SS_InsertionProcessor *ss_insertion_modulation_parallel_create(uint32_t type,
	uint32_t sample_rate, uint32_t max_buf_size) {
	(void)max_buf_size;
	const MP_Entry *entry = mp_entry(type);
	if(!entry) return NULL;
	SS_ModParallelFX *e = (SS_ModParallelFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = mp_process;
	e->base.set_parameter = mp_set_param;
	e->base.set_control = mp_set_control;
	e->base.reset = mp_reset;
	e->base.free = mp_free;
	e->defaults = entry->defaults;
	const double sr = (double)sample_rate;
	/* The left effect mixes one pair of reads into both of its sides; the
	 * right one reads a 32 kHz sample later for the right output. */
	e->first = ss_comb_mod_stage_create(entry->flanger ? SS_COMB_STAGE_FLANGER
		: SS_COMB_STAGE_CHORUS, sr, 0, true);
	e->second = ss_comb_stage_create(entry->second_kind, sr, 1);
	if(!e->first || !e->second) {
		mp_free(&e->base);
		return NULL;
	}
	ss_efx_lag_init(&e->first_lag_l, sr, 1);
	ss_efx_lag_init(&e->first_lag_r, sr, 2);
	ss_efx_lag_init(&e->second_lag, sr, 1);
	mp_reset(&e->base);
	return &e->base;
}
