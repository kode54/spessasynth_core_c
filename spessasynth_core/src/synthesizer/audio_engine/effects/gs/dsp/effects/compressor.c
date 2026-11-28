/**
 * compressor.c
 * Compressor (0x0130) — the Sound Canvas VA compressor.  Port of upstream
 * effects/gs/implementation/dsp/effects/compressor.ts.  Parameters: 1 sustain
 * (how fast the gain comes back), 2 attack (the makeup gain: the output
 * ceiling stays, the knee moves), 3 post gain, then the EQ, pan and level.
 *
 * The SC-VA and SC-8850 manuals list parameter 1 as Attack and 2 as Sustain,
 * the other way round from the names here.  Only the names differ: parameter 1
 * still sets how fast the gain recovers (0.09 to 2.25 per second) and
 * parameter 2 the makeup gain, like in Sound Canvas VA.
 */

#include "dynamics_effect.h"

typedef struct {
	SS_DynamicsFX fx;
	SS_EFXCompressor comp;
} SS_CompressorFX;

static const uint8_t CP_DEFAULTS[20] = {
	0x48, 0x64, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x40, 0x68
};

static int cp_update(void *dyn, const uint8_t *p) {
	SS_EFXCompressor *c = (SS_EFXCompressor *)dyn;
	/* 0.09 to 2.25 per second: 0 reaches the full gain in 11 s, 127 in 0.44 s. */
	ss_efx_compressor_set_recovery_rate(c, ss_efx_recovery_rate(p[0]));
	ss_efx_compressor_set_makeup(c, ss_efx_detector_gain(p[1]));
	return p[2];
}

static double cp_dyn_process(void *dyn, double x) {
	return ss_efx_compressor_process((SS_EFXCompressor *)dyn, x);
}
static void cp_dyn_clear(void *dyn) { ss_efx_compressor_clear((SS_EFXCompressor *)dyn); }
static void cp_dyn_free(void *dyn) { ss_efx_compressor_free((SS_EFXCompressor *)dyn); }

SS_InsertionProcessor *ss_insertion_compressor_create(uint32_t type, uint32_t sample_rate,
                                                      uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_CompressorFX *e = (SS_CompressorFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	ss_efx_dynamics_effect_init(&e->fx, type, sample_rate, CP_DEFAULTS, 1.0);
	e->fx.dynamics = &e->comp;
	e->fx.dyn_process = cp_dyn_process;
	e->fx.dyn_clear = cp_dyn_clear;
	e->fx.dyn_update = cp_update;
	e->fx.dyn_free = cp_dyn_free;
	e->fx.param_max[2] = 3; /* the post gain index */
	/* 1 ms lookahead. */
	ss_efx_compressor_init(&e->comp, (double)sample_rate, 0.001);
	e->fx.base.reset(&e->fx.base);
	return &e->fx.base;
}
