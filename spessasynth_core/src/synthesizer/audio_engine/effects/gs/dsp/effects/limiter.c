/**
 * limiter.c
 * Limiter (0x0131) — the Sound Canvas VA limiter.  Port of upstream
 * effects/gs/implementation/dsp/effects/limiter.ts.  Parameters: 1 threshold,
 * 2 ratio, 3 release, 4 post gain, then the EQ, pan and level.
 */

#include "dynamics_effect.h"
#include "../hardware.h"

typedef struct {
	SS_DynamicsFX fx;
	SS_EFXLimiter lim;
} SS_LimiterFX;

static const uint8_t LT_DEFAULTS[20] = {
	0x55, 0x03, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x40, 0x7f
};

static int lt_update(void *dyn, const uint8_t *p) {
	SS_EFXLimiter *l = (SS_EFXLimiter *)dyn;
	/* The threshold runs the other way: 0 is the highest detector gain (-59.8 dBFS). */
	ss_efx_limiter_set_threshold(l, ss_efx_detector_gain(127 - p[0]));
	ss_efx_limiter_set_ratio(l, p[1]);
	/* The gain grows by e in 63 ms (0) to 4.1 s (127): 4.98e-4 x the release
	 * word per 32 kHz sample.  That is 2% more than the word says (SC-VA's
	 * float seed, kept like the floor since it sets the fade-in). */
	const double release = pow(2.0, 14.975 - (double)p[2] / 21.16) / 32768.0;
	ss_efx_limiter_set_release(l, 1.0 / (SS_GS_HARDWARE_RATE * 4.9828e-4 * release));
	return p[3];
}

static double lt_dyn_process(void *dyn, double x) {
	return ss_efx_limiter_process((SS_EFXLimiter *)dyn, x);
}
static void lt_dyn_clear(void *dyn) { ss_efx_limiter_clear((SS_EFXLimiter *)dyn); }
static void lt_dyn_free(void *dyn) { ss_efx_limiter_free((SS_EFXLimiter *)dyn); }

SS_InsertionProcessor *ss_insertion_limiter_create(uint32_t type, uint32_t sample_rate,
                                                   uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_LimiterFX *e = (SS_LimiterFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	ss_efx_dynamics_effect_init(&e->fx, type, sample_rate, LT_DEFAULTS, 127.0 / 128.0);
	e->fx.dynamics = &e->lim;
	e->fx.dyn_process = lt_dyn_process;
	e->fx.dyn_clear = lt_dyn_clear;
	e->fx.dyn_update = lt_update;
	e->fx.dyn_free = lt_dyn_free;
	e->fx.param_max[1] = 3; /* the ratio index */
	e->fx.param_max[3] = 3; /* the post gain index */
	/* 3.75 ms lookahead. */
	ss_efx_limiter_init(&e->lim, (double)sample_rate, 0.00375);
	e->fx.base.reset(&e->fx.base);
	return &e->fx.base;
}
