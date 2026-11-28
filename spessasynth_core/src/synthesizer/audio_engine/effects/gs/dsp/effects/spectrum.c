/**
 * spectrum.c
 * Spectrum (0x0101) — the Sound Canvas VA 8-band graphic equalizer.  Port of
 * upstream effects/gs/implementation/dsp/effects/spectrum.ts: a mono 8-band
 * peaking EQ, panned.  Parameters: 1-8 band gains, 9 Q (limit 4), 19 pan,
 * 20 level.  EFX control source 1 modulates the pan, source 2 the level.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../blocks/mono_mix.h"
#include "../blocks/mono_pan.h"
#include "../blocks/peaking_band.h"

/* The peaking tables of the eight bands: 250, 500, 1000, 1250, 2000, 3150,
 * 4000 and 8000 Hz. */
#define SS_SPECTRUM_BANDS 8
static const int BAND_TABLES[SS_SPECTRUM_BANDS] = { 1, 4, 7, 8, 10, 12, 13, 16 };

typedef struct {
	SS_InsertionProcessor base;
	uint8_t parameters[20];
	int8_t control[2];
	SS_EFXMonoMix mix;
	SS_EFXPeaking bands[SS_SPECTRUM_BANDS];
	SS_EFXMonoPan pan;
} SS_SpectrumFX;

static const uint8_t SP_DEFAULTS[20] = {
	0x3c, 0x41, 0x43, 0x46, 0x42, 0x3f, 0x3c, 0x3b, 0x02, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x7f
};

static int sp_controlled(const SS_SpectrumFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void sp_update(SS_SpectrumFX *e) {
	const uint8_t *p = e->parameters;
	for(int b = 0; b < SS_SPECTRUM_BANDS; b++)
		ss_efx_peaking_entry(&e->bands[b], BAND_TABLES[b], p[8],
		                     ss_efx_peaking_gain(p[b]));
	ss_efx_mono_pan_set(&e->pan, sp_controlled(e, 0, 18),
	                    ss_efx_level_gain(sp_controlled(e, 1, 19)) * SS_EFX_STAGE_GAIN);
}

static void sp_clear(SS_SpectrumFX *e) {
	ss_efx_mono_mix_clear(&e->mix);
	for(int b = 0; b < SS_SPECTRUM_BANDS; b++) ss_efx_peaking_clear(&e->bands[b]);
	ss_efx_mono_pan_clear(&e->pan);
}

static void sp_process(SS_InsertionProcessor *self,
                       const float *iL, const float *iR,
                       float *oL, float *oR,
                       float *oRev, float *oCho, float *oDel,
                       int start, int n) {
	SS_SpectrumFX *e = (SS_SpectrumFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		double x = ss_efx_mono_mix_process(&e->mix, iL[i], iR[i]);
		for(int b = 0; b < SS_SPECTRUM_BANDS; b++)
			x = ss_efx_peaking_process(&e->bands[b], x);
		ss_efx_mono_pan_process(&e->pan, x);
		const double ol = e->pan.left;
		const double or = e->pan.right;
		oL[start + i] = (float)((double)oL[start + i] + ol);
		oR[start + i] = (float)((double)oR[start + i] + or);
		/* The sends take the processed output (after the pan), mono. */
		const double mono = (ol + or) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void sp_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_SpectrumFX *e = (SS_SpectrumFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	/* The Q index is 0-4; out-of-range values are ignored, like the hardware. */
	if(idx == 8 && v > 4) return;
	if(v < 0 || v > 127) return;
	e->parameters[idx] = (uint8_t)v;
	sp_update(e);
}

static void sp_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_SpectrumFX *e = (SS_SpectrumFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	sp_update(e);
}

static void sp_reset(SS_InsertionProcessor *self) {
	SS_SpectrumFX *e = (SS_SpectrumFX *)self;
	memcpy(e->parameters, SP_DEFAULTS, sizeof(SP_DEFAULTS));
	sp_clear(e);
	sp_update(e);
}

static void sp_free(SS_InsertionProcessor *self) {
	SS_SpectrumFX *e = (SS_SpectrumFX *)self;
	ss_efx_mono_mix_free(&e->mix);
	ss_efx_mono_pan_free(&e->pan);
	free(self);
}

SS_InsertionProcessor *ss_insertion_spectrum_create(uint32_t type, uint32_t sample_rate,
                                                    uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_SpectrumFX *e = (SS_SpectrumFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = sp_process;
	e->base.set_parameter = sp_set_param;
	e->base.set_control = sp_set_control;
	e->base.reset = sp_reset;
	e->base.free = sp_free;
	const double sr = (double)sample_rate;
	ss_efx_mono_mix_init(&e->mix, sr);
	for(int b = 0; b < SS_SPECTRUM_BANDS; b++) ss_efx_peaking_init(&e->bands[b], sr);
	ss_efx_mono_pan_init(&e->pan, sr);
	sp_reset(&e->base);
	return &e->base;
}
