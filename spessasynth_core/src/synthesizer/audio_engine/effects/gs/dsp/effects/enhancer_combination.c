/*
 * enhancer_combination.c
 * EH -> Chorus, Flanger, Delay (0x0206-0x0208) — the Sound Canvas VA model.
 * Port of upstream
 * effects/gs/implementation/dsp/effects/{enhancer_combination,
 * enhancer_combinations}.ts: a stereo enhancer is the dry signal, the mono sum
 * of its sides feeds the chorus, flanger or delay, then the balance and the
 * 2-band EQ per side.  Parameters: 1 sensitivity, 2 mix level, 6-9 the second
 * stage, 10 balance, 17 low gain, 18 high gain, 20 level.  EFX control source
 * 1 modulates the sensitivity, source 2 the balance.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../blocks/enhancer.h"
#include "../blocks/mono_mix.h"
#include "../blocks/stereo_output.h"
#include "combination_stage.h"

/* The enhancer input's gain. */
#define EH_INPUT_GAIN (127.0 / 128.0)

typedef struct {
	SS_InsertionProcessor base;
	const uint8_t *defaults;
	uint8_t parameters[20];
	uint8_t param_max[20];
	int8_t control[2];
	SS_EFXEnhancer enhancer_l, enhancer_r;
	SS_EFXMonoMix mix;
	SS_CombStage *stage;
	SS_GSStereoOutput output;
	bool enhance_right;
} SS_EnhCombFX;

static const uint8_t EHC_DEFAULTS[20] = {
	0x40, 0x7f, 0x00, 0x00, 0x00, 0x40, 0x08, 0x65, 0x00, 0x40,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x00, 0x50
};
static const uint8_t EHF_DEFAULTS[20] = {
	0x40, 0x7f, 0x00, 0x00, 0x00, 0x10, 0x0b, 0x18, 0x68, 0x30,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x00, 0x60
};
static const uint8_t EHD_DEFAULTS[20] = {
	0x40, 0x7f, 0x00, 0x00, 0x00, 0x6f, 0x50, 0x7f, 0x00, 0x30,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x00, 0x58
};

static int eh_controlled(const SS_EnhCombFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void eh_update(SS_EnhCombFX *e) {
	const uint8_t *p = e->parameters;
	/* The sensitivity is 0 dB at 16 and grows linearly, the mix follows the
	 * level curve. */
	int sensitivity = eh_controlled(e, 0, 0);
	if(sensitivity < 1) sensitivity = 1;
	const double sens = sensitivity / 16.0;
	const double mix = ss_efx_level_gain(p[1]);
	ss_efx_enhancer_set(&e->enhancer_l, sens, mix);
	ss_efx_enhancer_set(&e->enhancer_r, e->enhance_right ? sens : 0.0, mix);
	e->stage->update(e->stage, p, 5, p[8]);
	ss_gs_stereo_output_set(&e->output, eh_controlled(e, 1, 9), p[16], p[17],
		ss_efx_level_gain(p[19]) * SS_EFX_STAGE_GAIN);
}

static void eh_clear(SS_EnhCombFX *e) {
	ss_efx_enhancer_clear(&e->enhancer_l);
	ss_efx_enhancer_clear(&e->enhancer_r);
	ss_efx_mono_mix_clear(&e->mix);
	e->stage->clear(e->stage);
	ss_gs_stereo_output_clear(&e->output);
}

static void eh_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_EnhCombFX *e = (SS_EnhCombFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		const double l = ss_efx_enhancer_process(&e->enhancer_l, iL[i] * EH_INPUT_GAIN);
		const double r = ss_efx_enhancer_process(&e->enhancer_r, iR[i] * EH_INPUT_GAIN);
		e->stage->process(e->stage,
			ss_efx_mono_mix_process(&e->mix, l, r) * SS_COMB_STAGE_MIX_GAIN);
		ss_gs_stereo_output_process(&e->output, l, e->stage->left, r, e->stage->right);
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

static void eh_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_EnhCombFX *e = (SS_EnhCombFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v > e->param_max[idx]) return;
	e->parameters[idx] = (uint8_t)v;
	eh_update(e);
}

static void eh_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_EnhCombFX *e = (SS_EnhCombFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	eh_update(e);
}

static void eh_reset(SS_InsertionProcessor *self) {
	SS_EnhCombFX *e = (SS_EnhCombFX *)self;
	memcpy(e->parameters, e->defaults, sizeof(e->parameters));
	eh_clear(e);
	eh_update(e);
}

static void eh_free(SS_InsertionProcessor *self) {
	SS_EnhCombFX *e = (SS_EnhCombFX *)self;
	ss_comb_stage_free(e->stage);
	ss_efx_mono_mix_free(&e->mix);
	free(e);
}

static SS_InsertionProcessor *enh_comb_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size, const uint8_t *defaults, int stage_kind, bool enhance_right) {
	(void)max_buf_size;
	SS_EnhCombFX *e = (SS_EnhCombFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = eh_process;
	e->base.set_parameter = eh_set_param;
	e->base.set_control = eh_set_control;
	e->base.reset = eh_reset;
	e->base.free = eh_free;
	e->defaults = defaults;
	e->enhance_right = enhance_right;
	memset(e->param_max, 0x7f, sizeof(e->param_max));
	const double sr = (double)sample_rate;
	/* The shared stage reads the left input one 32 kHz sample late. */
	e->stage = ss_comb_stage_create(stage_kind, sr, -1);
	if(!e->stage) {
		free(e);
		return NULL;
	}
	ss_efx_enhancer_init(&e->enhancer_l, sr);
	ss_efx_enhancer_init(&e->enhancer_r, sr);
	ss_efx_mono_mix_init(&e->mix, sr);
	ss_gs_stereo_output_init(&e->output, sr);
	eh_reset(&e->base);
	return &e->base;
}

SS_InsertionProcessor *ss_insertion_enhancer_chorus_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	/* The right side is not enhanced, it only mixes the right enhancer's dry
	 * signal (the SC-88Pro does the same). */
	return enh_comb_create(type, sample_rate, max_buf_size, EHC_DEFAULTS,
		SS_COMB_STAGE_CHORUS, false);
}

SS_InsertionProcessor *ss_insertion_enhancer_flanger_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	return enh_comb_create(type, sample_rate, max_buf_size, EHF_DEFAULTS,
		SS_COMB_STAGE_FLANGER, false);
}

SS_InsertionProcessor *ss_insertion_enhancer_delay_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	return enh_comb_create(type, sample_rate, max_buf_size, EHD_DEFAULTS,
		SS_COMB_STAGE_DELAY, true);
}
