/*
 * universal.c
 * Port of upstream effects/xg/implementation/dsp/effects/{thru,no_effect}.ts.
 */
#include <stdlib.h>
#include <string.h>

#include "universal.h"

static const int16_t ZERO_DEFAULTS[SS_XG_PARAM_COUNT] = { 0 };

static void noop_update(SS_XGEffect *e) { (void)e; }
static void noop_clear(SS_XGEffect *e) { (void)e; }
static void universal_destroy(SS_XGEffect *e) { free(e); }

static void thru_render(SS_XGEffect *e, const float *iL, const float *iR,
                        float *oL, float *oR, int n) {
	(void)e;
	memcpy(oL, iL, (size_t)n * sizeof(float));
	memcpy(oR, iR, (size_t)n * sizeof(float));
}
static void no_effect_render(SS_XGEffect *e, const float *iL, const float *iR,
                             float *oL, float *oR, int n) {
	(void)e; (void)iL; (void)iR;
	memset(oL, 0, (size_t)n * sizeof(float));
	memset(oR, 0, (size_t)n * sizeof(float));
}

static SS_XGEffect *universal_new(double sr, SS_DSPDelayMemory *memory, SS_XGBlock block,
                                  uint32_t type, void (*render)(SS_XGEffect *, const float *, const float *, float *, float *, int)) {
	SS_XGEffect *e = (SS_XGEffect *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	ss_xg_effect_init(e, sr, memory, block);
	e->type = type;
	e->defaults = ZERO_DEFAULTS;
	e->mix_law = SS_XG_MIX_NONE;
	e->update = noop_update;
	e->render = render;
	e->clear = noop_clear;
	e->destroy = universal_destroy;
	ss_xg_effect_reset(e);
	return e;
}
SS_XGEffect *ss_xg_thru_new(double sr, SS_DSPDelayMemory *memory, SS_XGBlock block) {
	return universal_new(sr, memory, block, 0x4000, thru_render);
}
SS_XGEffect *ss_xg_no_effect_new(double sr, SS_DSPDelayMemory *memory, SS_XGBlock block) {
	return universal_new(sr, memory, block, 0x0000, no_effect_render);
}
