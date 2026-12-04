/*
 * xg_effect.c
 * Port of upstream effects/xg/implementation/dsp/xg_effect.ts.
 */
#include <string.h>

#include "xg_effect.h"
#include "levels.h"

void ss_xg_effect_init(SS_XGEffect *e, double sampleRate, SS_DSPDelayMemory *memory, SS_XGBlock block) {
	e->type = 0;
	e->sample_rate = sampleRate;
	e->block = block;
	e->variation = (block == SS_XG_BLOCK_VARIATION || block == SS_XG_BLOCK_INSERTION);
	e->memory = memory;
	e->defaults = NULL;
	e->ranges = NULL;
	e->mix_law = SS_XG_MIX_NONE;
	e->dry = 0; e->wet = 1;
	e->insertion_connection = false;
	e->update = NULL; e->render = NULL; e->clear = NULL; e->destroy = NULL;
	memset(e->parameters, 0, sizeof(e->parameters));
	/* This type's lines start where every other type's do. */
	ss_dsp_delay_memory_rewind(memory);
}
void ss_xg_effect_apply(SS_XGEffect *e) {
	const int value = e->parameters[SS_XG_DRY_WET];
	e->dry = e->insertion_connection ? ss_xg_dry_gain(e->mix_law, value) : 0;
	e->wet = e->insertion_connection ? ss_xg_wet_gain(e->mix_law, value) : 1;
	if(e->update) e->update(e);
}
void ss_xg_effect_reset(SS_XGEffect *e) {
	if(e->defaults) memcpy(e->parameters, e->defaults, sizeof(e->parameters));
	if(e->clear) e->clear(e);
	ss_xg_effect_apply(e);
}
static void range_of(const SS_XGEffect *e, int param, int *low, int *high) {
	*low = 0; *high = 127;
	if(e->ranges) {
		for(const SS_XGParamRange *r = e->ranges; r->param >= 0; r++) {
			if(r->param == param) { *low = r->low; *high = r->high; return; }
		}
	}
}
bool ss_xg_effect_set_parameter(SS_XGEffect *e, int param, int value) {
	if(param < 0 || param >= SS_XG_PARAM_COUNT) return false;
	int low, high;
	range_of(e, param, &low, &high);
	int clamped = value < low ? low : (value > high ? high : value);
	if(clamped == e->parameters[param]) return false;
	e->parameters[param] = (int16_t)clamped;
	ss_xg_effect_apply(e);
	return true;
}
void ss_xg_effect_get_snapshot(const SS_XGEffect *e, int16_t out[SS_XG_PARAM_COUNT]) {
	memcpy(out, e->parameters, sizeof(e->parameters));
}
void ss_xg_effect_process(SS_XGEffect *e, const float *iL, const float *iR,
                          float *oL, float *oR, int n, bool insertionConnection) {
	if(insertionConnection != e->insertion_connection) {
		e->insertion_connection = insertionConnection;
		ss_xg_effect_apply(e);
	}
	if(e->render) e->render(e, iL, iR, oL, oR, n);
}
