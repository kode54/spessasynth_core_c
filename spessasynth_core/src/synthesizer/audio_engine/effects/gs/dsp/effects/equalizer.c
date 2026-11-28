/**
 * equalizer.c
 * StereoEQ (0x0100) — the Sound Canvas VA 4-band stereo equalizer. Port of
 * upstream effects/gs/implementation/dsp/effects/equalizer.ts: each channel
 * runs a low and high shelf (the "EQ" box) and two constant-Q peaking bands.
 * Parameters: 1 low frequency (200/400 Hz), 2 low gain, 3 high frequency
 * (4k/8k), 4 high gain, 5-7 mid 1 frequency/Q/gain, 8-10 mid 2, 20 level.
 * EFX control source 1 modulates the level.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../blocks/first_order_filter.h"
#include "../blocks/peaking_band.h"

/* The real hardware shelf corners (the low shelves sit above their labels). */
#define LOW_200 224.5
#define LOW_400 425.0
#define HIGH_4K 3969.0
#define HIGH_8K 8012.0

typedef struct {
	SS_InsertionProcessor base;
	double sample_rate;
	uint8_t parameters[20];
	int8_t control[2];
	SS_GSFirstOrder lowL, highL, lowR, highR;
	SS_EFXPeaking mid1L, mid1R, mid2L, mid2R;
	double gain;
} SS_StereoEQFX;

static const uint8_t SEQ_DEFAULTS[20] = {
	0x01, 0x45, 0x01, 0x34, 0x48, 0x00, 0x48, 0x38, 0x00, 0x38,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7f
};

static int seq_controlled(const SS_StereoEQFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void seq_update(SS_StereoEQFX *e) {
	const uint8_t *p = e->parameters;
	const double low = p[0] ? LOW_400 : LOW_200;
	const double high = p[2] ? HIGH_8K : HIGH_4K;
	const double lowGain = ss_efx_shelf_gain(p[1]);
	const double highGain = ss_efx_shelf_gain(p[3]);
	ss_gs_fo_low_shelf(&e->lowL, low, lowGain);
	ss_gs_fo_high_shelf(&e->highL, high, highGain);
	ss_gs_fo_low_shelf(&e->lowR, low, lowGain);
	ss_gs_fo_high_shelf(&e->highR, high, highGain);
	ss_efx_peaking_parameters(&e->mid1L, p[4], p[5], p[6]);
	ss_efx_peaking_parameters(&e->mid1R, p[4], p[5], p[6]);
	ss_efx_peaking_parameters(&e->mid2L, p[7], p[8], p[9]);
	ss_efx_peaking_parameters(&e->mid2R, p[7], p[8], p[9]);
	/* The EQ input has one more 127/128 than the output stage. */
	e->gain = (ss_efx_level_gain(seq_controlled(e, 0, 19)) * SS_EFX_STAGE_GAIN * 127.0) / 128.0;
}

static void seq_clear(SS_StereoEQFX *e) {
	ss_gs_fo_clear(&e->lowL); ss_gs_fo_clear(&e->highL);
	ss_gs_fo_clear(&e->lowR); ss_gs_fo_clear(&e->highR);
	ss_efx_peaking_clear(&e->mid1L); ss_efx_peaking_clear(&e->mid1R);
	ss_efx_peaking_clear(&e->mid2L); ss_efx_peaking_clear(&e->mid2R);
}

static double seq_channel(SS_StereoEQFX *e, double x,
                          SS_GSFirstOrder *low, SS_GSFirstOrder *high,
                          SS_EFXPeaking *mid1, SS_EFXPeaking *mid2) {
	x = ss_gs_fo_process(low, (float)x);
	x = ss_gs_fo_process(high, (float)x);
	x = ss_efx_peaking_process(mid1, x);
	x = ss_efx_peaking_process(mid2, x);
	return x;
}

static void seq_process(SS_InsertionProcessor *self,
                        const float *iL, const float *iR,
                        float *oL, float *oR,
                        float *oRev, float *oCho, float *oDel,
                        int start, int n) {
	SS_StereoEQFX *e = (SS_StereoEQFX *)self;
	const double gain = e->gain;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		const double l = seq_channel(e, iL[i], &e->lowL, &e->highL, &e->mid1L, &e->mid2L) * gain;
		const double r = seq_channel(e, iR[i], &e->lowR, &e->highR, &e->mid1R, &e->mid2R) * gain;
		oL[start + i] = (float)((double)oL[start + i] + l);
		oR[start + i] = (float)((double)oR[start + i] + r);
		/* The sends take the processed output (after the level), mono. */
		const double mono = (l + r) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void seq_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_StereoEQFX *e = (SS_StereoEQFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	/* Switches and Q indices ignore out-of-range values, like the hardware. */
	int limit = 127;
	if(idx == 0 || idx == 2) limit = 1;
	else if(idx == 5 || idx == 8) limit = 4;
	if(v > limit || v < 0) return;
	e->parameters[idx] = (uint8_t)v;
	seq_update(e);
}

static void seq_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_StereoEQFX *e = (SS_StereoEQFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	seq_update(e);
}

static void seq_reset(SS_InsertionProcessor *self) {
	SS_StereoEQFX *e = (SS_StereoEQFX *)self;
	memcpy(e->parameters, SEQ_DEFAULTS, sizeof(SEQ_DEFAULTS));
	seq_clear(e);
	seq_update(e);
}

static void seq_free(SS_InsertionProcessor *self) { free(self); }

SS_InsertionProcessor *ss_insertion_stereo_eq_create(uint32_t type, uint32_t sample_rate,
                                                     uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_StereoEQFX *e = (SS_StereoEQFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = seq_process;
	e->base.set_parameter = seq_set_param;
	e->base.set_control = seq_set_control;
	e->base.reset = seq_reset;
	e->base.free = seq_free;
	e->sample_rate = (double)sample_rate;
	const double sr = (double)sample_rate;
	ss_gs_fo_init(&e->lowL, sr); ss_gs_fo_init(&e->highL, sr);
	ss_gs_fo_init(&e->lowR, sr); ss_gs_fo_init(&e->highR, sr);
	ss_efx_peaking_init(&e->mid1L, sr); ss_efx_peaking_init(&e->mid1R, sr);
	ss_efx_peaking_init(&e->mid2L, sr); ss_efx_peaking_init(&e->mid2R, sr);
	seq_reset(&e->base);
	return &e->base;
}