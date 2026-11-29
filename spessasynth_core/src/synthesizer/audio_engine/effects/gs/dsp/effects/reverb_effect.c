/*
 * reverb_effect.c
 * Port of upstream
 * effects/gs/implementation/dsp/effects/reverb_effect.ts.
 */
#include "reverb_effect.h"

#include "../glue.h"

int ss_efx_reverb_controlled(const SS_ReverbFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

void ss_efx_reverb_effect_set_output(SS_ReverbFX *e, int balance, double gain) {
	const uint8_t *p = e->parameters;
	const double lowGain = ss_efx_shelf_gain(p[16]);
	const double highGain = ss_efx_shelf_gain(p[17]);
	ss_efx_shelf_eq_set_low(&e->shelvesL, SS_EFX_SHELF_LOW_200, lowGain);
	ss_efx_shelf_eq_set_high(&e->shelvesL, SS_EFX_SHELF_HIGH_4K, highGain);
	ss_efx_shelf_eq_set_low(&e->shelvesR, SS_EFX_SHELF_LOW_200, lowGain);
	ss_efx_shelf_eq_set_high(&e->shelvesR, SS_EFX_SHELF_HIGH_4K, highGain);
	e->dry = ss_efx_balance_dry(balance) * gain;
	e->wet = ss_efx_balance_wet(balance) * gain * e->wetGain;
}

static void rv_process(SS_InsertionProcessor *self,
                       const float *iL, const float *iR,
                       float *oL, float *oR,
                       float *oRev, float *oCho, float *oDel,
                       int start, int n) {
	SS_ReverbFX *e = (SS_ReverbFX *)self;
	void (*const rev_process)(void *, double) = e->rev_process;
	void *const reverb = e->reverb;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	const double dry = e->dry, wet = e->wet;
	for(int i = 0; i < n; i++) {
		const double l = iL[i], r = iR[i];
		rev_process(reverb, ss_efx_mono_mix_process(&e->mix, l, r));
		const SS_GSReverbIO *io = (SS_GSReverbIO *)reverb;
		const double ol = ss_efx_shelf_eq_process(&e->shelvesL, dry * l + wet * io->left);
		const double or = ss_efx_shelf_eq_process(&e->shelvesR, dry * r + wet * io->right);
		oL[start + i] = (float)((double)oL[start + i] + ol);
		oR[start + i] = (float)((double)oR[start + i] + or);
		/* The sends take the processed output, mono. */
		const double mono = (ol + or) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void rv_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_ReverbFX *e = (SS_ReverbFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	/* Like the hardware, a value above the type's limit is ignored. */
	if(v < 0 || v > e->param_max[idx]) return;
	e->parameters[idx] = (uint8_t)v;
	e->update(e);
}

static void rv_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_ReverbFX *e = (SS_ReverbFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	e->update(e);
}

static void rv_reset(SS_InsertionProcessor *self) {
	SS_ReverbFX *e = (SS_ReverbFX *)self;
	memcpy(e->parameters, e->defaults, sizeof(e->parameters));
	ss_efx_mono_mix_clear(&e->mix);
	e->rev_clear(e->reverb);
	ss_efx_shelf_eq_clear(&e->shelvesL);
	ss_efx_shelf_eq_clear(&e->shelvesR);
	e->update(e);
}

void ss_efx_reverb_effect_init(SS_ReverbFX *e, uint32_t type, uint32_t sample_rate,
                               const uint8_t *defaults, double wetGain) {
	e->base.type = type;
	e->base.process = rv_process;
	e->base.set_parameter = rv_set_param;
	e->base.set_control = rv_set_control;
	e->base.reset = rv_reset;
	e->base.free = ss_efx_reverb_effect_free;
	e->defaults = defaults;
	e->wetGain = wetGain;
	for(int i = 0; i < 20; i++) e->param_max[i] = 127;
	const double sr = (double)sample_rate;
	ss_efx_mono_mix_init(&e->mix, sr);
	ss_efx_shelf_eq_init(&e->shelvesL, sr);
	ss_efx_shelf_eq_init(&e->shelvesR, sr);
}

void ss_efx_reverb_effect_free(SS_InsertionProcessor *self) {
	SS_ReverbFX *e = (SS_ReverbFX *)self;
	ss_efx_mono_mix_free(&e->mix);
	if(e->rev_free) e->rev_free(e->reverb);
	free(e);
}
