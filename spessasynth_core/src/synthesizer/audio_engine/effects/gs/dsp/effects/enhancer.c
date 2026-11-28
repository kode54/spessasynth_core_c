/**
 * enhancer.c
 * Enhancer (0x0102) — the Sound Canvas VA high frequency enhancer.  Port of
 * upstream effects/gs/implementation/dsp/effects/enhancer.ts: a stereo HF
 * enhancer, then the 2-band EQ.  Parameters: 1 sensitivity, 2 mix level,
 * 17 low gain, 18 high gain, 20 level.  EFX control source 1 modulates the
 * sensitivity, source 2 the mix level.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../blocks/enhancer.h"
#include "../blocks/shelf_eq.h"

typedef struct {
	SS_InsertionProcessor base;
	uint8_t parameters[20];
	int8_t control[2];
	SS_EFXEnhancer enhancerL, enhancerR;
	SS_EFXShelfEQ shelvesL, shelvesR;
	double gain;
} SS_EnhancerFX;

static const uint8_t EN_DEFAULTS[20] = {
	0x40, 0x7f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x43, 0x40, 0x00, 0x7f
};

static int en_controlled(const SS_EnhancerFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void en_update(SS_EnhancerFX *e) {
	const uint8_t *p = e->parameters;
	/* The sensitivity is 0 dB at 16 and grows linearly, the mix follows the
	 * level curve. */
	int sensitivity = en_controlled(e, 0, 0);
	if(sensitivity < 1) sensitivity = 1;
	const double mix = ss_efx_level_gain(en_controlled(e, 1, 1));
	ss_efx_enhancer_set(&e->enhancerL, (double)sensitivity / 16.0, mix);
	ss_efx_enhancer_set(&e->enhancerR, (double)sensitivity / 16.0, mix);
	const double lowGain = ss_efx_shelf_gain(p[16]);
	const double highGain = ss_efx_shelf_gain(p[17]);
	ss_efx_shelf_eq_set_low(&e->shelvesL, SS_EFX_SHELF_LOW_200, lowGain);
	ss_efx_shelf_eq_set_high(&e->shelvesL, SS_EFX_SHELF_HIGH_4K, highGain);
	ss_efx_shelf_eq_set_low(&e->shelvesR, SS_EFX_SHELF_LOW_200, lowGain);
	ss_efx_shelf_eq_set_high(&e->shelvesR, SS_EFX_SHELF_HIGH_4K, highGain);
	/* The enhancer input has one more 127/128 than the output stage. */
	e->gain = (ss_efx_level_gain(p[19]) * SS_EFX_STAGE_GAIN * 127.0) / 128.0;
}

static void en_clear(SS_EnhancerFX *e) {
	ss_efx_enhancer_clear(&e->enhancerL);
	ss_efx_enhancer_clear(&e->enhancerR);
	ss_efx_shelf_eq_clear(&e->shelvesL);
	ss_efx_shelf_eq_clear(&e->shelvesR);
}

static void en_process(SS_InsertionProcessor *self,
                       const float *iL, const float *iR,
                       float *oL, float *oR,
                       float *oRev, float *oCho, float *oDel,
                       int start, int n) {
	SS_EnhancerFX *e = (SS_EnhancerFX *)self;
	const double gain = e->gain;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		const double l = ss_efx_shelf_eq_process(&e->shelvesL,
		                 ss_efx_enhancer_process(&e->enhancerL, iL[i])) * gain;
		const double r = ss_efx_shelf_eq_process(&e->shelvesR,
		                 ss_efx_enhancer_process(&e->enhancerR, iR[i])) * gain;
		oL[start + i] = (float)((double)oL[start + i] + l);
		oR[start + i] = (float)((double)oR[start + i] + r);
		/* The sends take the processed output (after the level), mono. */
		const double mono = (l + r) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void en_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_EnhancerFX *e = (SS_EnhancerFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v > 127) return;
	e->parameters[idx] = (uint8_t)v;
	en_update(e);
}

static void en_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_EnhancerFX *e = (SS_EnhancerFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	en_update(e);
}

static void en_reset(SS_InsertionProcessor *self) {
	SS_EnhancerFX *e = (SS_EnhancerFX *)self;
	memcpy(e->parameters, EN_DEFAULTS, sizeof(EN_DEFAULTS));
	en_clear(e);
	en_update(e);
}

static void en_free(SS_InsertionProcessor *self) { free(self); }

SS_InsertionProcessor *ss_insertion_enhancer_create(uint32_t type, uint32_t sample_rate,
                                                    uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_EnhancerFX *e = (SS_EnhancerFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = en_process;
	e->base.set_parameter = en_set_param;
	e->base.set_control = en_set_control;
	e->base.reset = en_reset;
	e->base.free = en_free;
	const double sr = (double)sample_rate;
	ss_efx_enhancer_init(&e->enhancerL, sr);
	ss_efx_enhancer_init(&e->enhancerR, sr);
	ss_efx_shelf_eq_init(&e->shelvesL, sr);
	ss_efx_shelf_eq_init(&e->shelvesR, sr);
	en_reset(&e->base);
	return &e->base;
}
