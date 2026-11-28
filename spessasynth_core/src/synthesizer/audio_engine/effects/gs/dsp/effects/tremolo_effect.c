/**
 * tremolo_effect.c
 * Tremolo (0x0125) and Auto Pan (0x0126) — the Sound Canvas VA model. Port of
 * upstream effects/gs/implementation/dsp/effects/tremolo_effect.ts: per
 * channel DC blocker -> LFO gain -> shelf EQ. Parameters: 1 wave, 2 rate
 * (Rate1), 3 depth, 17 low gain, 18 high gain, 20 level. EFX control source 1
 * modulates the rate, source 2 the depth. Auto pan runs the LFO against the
 * two channels (a linear crossfade).
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "../blocks/first_order_filter.h"
#include "../blocks/tremolo.h"

#define LOW_200 224.5
#define HIGH_4K 3969.0
#define DC_BLOCKER_HZ 19.88

typedef struct {
	SS_InsertionProcessor base;
	double sample_rate;
	uint8_t parameters[20];
	int8_t control[2];
	SS_EFXTremolo tremolo;
	SS_GSFirstOrder dcL, dcR, lowL, highL, lowR, highR;
	double gain;
} SS_TremoloFX;

static const uint8_t TR_DEFAULTS[20] = {
	0x01, 0x3c, 0x60, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x00, 0x7f
};

static int tr_controlled(const SS_TremoloFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void tr_update(SS_TremoloFX *e) {
	const uint8_t *p = e->parameters;
	ss_efx_tremolo_set_wave(&e->tremolo, p[0]);
	ss_efx_tremolo_set_rate(&e->tremolo, ss_efx_rate1(tr_controlled(e, 0, 1)));
	ss_efx_tremolo_set_depth(&e->tremolo, ss_efx_level_gain(tr_controlled(e, 1, 2)));
	const double lowGain = ss_efx_shelf_gain(p[16]);
	const double highGain = ss_efx_shelf_gain(p[17]);
	ss_gs_fo_low_shelf(&e->lowL, LOW_200, lowGain);
	ss_gs_fo_high_shelf(&e->highL, HIGH_4K, highGain);
	ss_gs_fo_low_shelf(&e->lowR, LOW_200, lowGain);
	ss_gs_fo_high_shelf(&e->highR, HIGH_4K, highGain);
	/* The input and the gain stage each have one more 127/128 than the stage. */
	e->gain = ss_efx_level_gain(p[19]) * SS_EFX_STAGE_GAIN * (127.0 / 128.0) * (127.0 / 128.0);
}

static void tr_clear(SS_TremoloFX *e) {
	ss_efx_tremolo_clear(&e->tremolo);
	ss_gs_fo_clear(&e->dcL); ss_gs_fo_clear(&e->dcR);
	ss_gs_fo_clear(&e->lowL); ss_gs_fo_clear(&e->highL);
	ss_gs_fo_clear(&e->lowR); ss_gs_fo_clear(&e->highR);
}

static void tr_process(SS_InsertionProcessor *self,
                       const float *iL, const float *iR,
                       float *oL, float *oR,
                       float *oRev, float *oCho, float *oDel,
                       int start, int n) {
	SS_TremoloFX *e = (SS_TremoloFX *)self;
	const double gain = e->gain;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		ss_efx_tremolo_process(&e->tremolo);
		const double l = ss_gs_fo_process(&e->dcL, iL[i]) * e->tremolo.left;
		const double r = ss_gs_fo_process(&e->dcR, iR[i]) * e->tremolo.right;
		const double ol = ss_gs_fo_process(&e->highL, ss_gs_fo_process(&e->lowL, (float)l)) * gain;
		const double or = ss_gs_fo_process(&e->highR, ss_gs_fo_process(&e->lowR, (float)r)) * gain;
		oL[start + i] = (float)((double)oL[start + i] + ol);
		oR[start + i] = (float)((double)oR[start + i] + or);
		const double mono = (ol + or) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void tr_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_TremoloFX *e = (SS_TremoloFX *)self;
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(idx == 0 && v > 4) return; /* wave switch */
	if(v < 0 || v > 127) return;
	e->parameters[idx] = (uint8_t)v;
	tr_update(e);
}

static void tr_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_TremoloFX *e = (SS_TremoloFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	tr_update(e);
}

static void tr_reset(SS_InsertionProcessor *self) {
	SS_TremoloFX *e = (SS_TremoloFX *)self;
	memcpy(e->parameters, TR_DEFAULTS, sizeof(TR_DEFAULTS));
	tr_clear(e);
	tr_update(e);
}

static void tr_free(SS_InsertionProcessor *self) { free(self); }

SS_InsertionProcessor *ss_insertion_tremolo_pan_create(uint32_t type, uint32_t sample_rate,
                                                       uint32_t max_buf_size, bool pan) {
	(void)max_buf_size;
	SS_TremoloFX *e = (SS_TremoloFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = tr_process;
	e->base.set_parameter = tr_set_param;
	e->base.set_control = tr_set_control;
	e->base.reset = tr_reset;
	e->base.free = tr_free;
	e->sample_rate = (double)sample_rate;
	const double sr = (double)sample_rate;
	ss_efx_tremolo_init(&e->tremolo, sr);
	ss_efx_tremolo_set_pan(&e->tremolo, pan);
	ss_gs_fo_init(&e->dcL, sr); ss_gs_fo_highpass(&e->dcL, DC_BLOCKER_HZ);
	ss_gs_fo_init(&e->dcR, sr); ss_gs_fo_highpass(&e->dcR, DC_BLOCKER_HZ);
	ss_gs_fo_init(&e->lowL, sr); ss_gs_fo_init(&e->highL, sr);
	ss_gs_fo_init(&e->lowR, sr); ss_gs_fo_init(&e->highR, sr);
	tr_reset(&e->base);
	return &e->base;
}

SS_InsertionProcessor *ss_insertion_tremolo_create(uint32_t type, uint32_t sample_rate,
                                                   uint32_t max_buf_size) {
	return ss_insertion_tremolo_pan_create(type, sample_rate, max_buf_size, false);
}