/*
 * effect_block.c
 * Port of upstream effects/xg/implementation/effect.ts (DefaultXGEffect).
 */
#include <stdlib.h>
#include <string.h>

#include "effect_block.h"

static SS_XGEffect *runner_find(SS_XGBlockRunner *r, uint32_t type) {
	for(size_t i = 0; i < r->count; i++)
		if(r->types[i] == type) return r->effects[i];
	return NULL;
}
static void runner_load(SS_XGBlockRunner *r, uint32_t type) {
	r->type = type;
	/* Per the XG spec, a missing type uses its basic one (LSB 0), then the fallback. */
	SS_XGEffect *e = runner_find(r, type);
	if(!e) e = runner_find(r, type & 0xff00);
	if(!e) e = r->fallback;
	r->effect = e;
	if(e) ss_xg_effect_reset(e);
	r->edited = false;
}

void ss_xg_block_runner_init(SS_XGBlockRunner *r, SS_XGBlock block,
                             const SS_XGEffectEntry *entries, size_t count,
                             uint32_t default_type, uint32_t fallback_type,
                             double sample_rate, int max_buffer_size) {
	memset(r, 0, sizeof(*r));
	r->block = block;
	r->sample_rate = sample_rate;
	r->max_buffer_size = max_buffer_size;
	ss_dsp_delay_memory_init(&r->memory);
	r->effects = (SS_XGEffect **)calloc(count ? count : 1, sizeof(SS_XGEffect *));
	r->types = (uint32_t *)calloc(count ? count : 1, sizeof(uint32_t));
	r->count = 0;
	/* Only one type runs at a time, so they all share one delay memory. Each create
	 * rewinds the memory, so every type's lines start at the beginning. */
	for(size_t i = 0; i < count; i++) {
		SS_XGEffect *e = entries[i].create(sample_rate, &r->memory, block);
		if(!e) continue;
		r->effects[r->count] = e;
		r->types[r->count] = entries[i].type;
		r->count++;
	}
	r->fallback = runner_find(r, fallback_type);
	r->default_type = default_type;
	r->output_left = (float *)calloc(max_buffer_size, sizeof(float));
	r->output_right = (float *)calloc(max_buffer_size, sizeof(float));
	r->edited = false;
	runner_load(r, default_type);
}
void ss_xg_block_runner_free(SS_XGBlockRunner *r) {
	for(size_t i = 0; i < r->count; i++) {
		if(r->effects[i]->destroy) r->effects[i]->destroy(r->effects[i]);
	}
	free(r->effects); free(r->types);
	ss_dsp_delay_memory_free(&r->memory);
	free(r->output_left); free(r->output_right);
	memset(r, 0, sizeof(*r));
}
void ss_xg_block_runner_set_type(SS_XGBlockRunner *r, uint32_t type) {
	/* The MU2000 ignores a select of the type it already has, unless edited. */
	if(type == r->type && !r->edited) return;
	runner_load(r, type);
}
uint32_t ss_xg_block_runner_get_type(const SS_XGBlockRunner *r) { return r->type; }
void ss_xg_block_runner_reset(SS_XGBlockRunner *r) { runner_load(r, r->default_type); }
void ss_xg_block_runner_set_parameter(SS_XGBlockRunner *r, int param, int value) {
	/* The MU2000 does not count writing the current value as an edit. */
	if(r->effect && ss_xg_effect_set_parameter(r->effect, param, value)) r->edited = true;
}
void ss_xg_block_runner_get_snapshot(const SS_XGBlockRunner *r, uint32_t *type, int16_t params[SS_XG_PARAM_COUNT]) {
	*type = r->type;
	if(r->effect) ss_xg_effect_get_snapshot(r->effect, params);
	else memset(params, 0, SS_XG_PARAM_COUNT * sizeof(int16_t));
}
void ss_xg_block_runner_apply_snapshot(SS_XGBlockRunner *r, uint32_t type, const int16_t *params, int count) {
	runner_load(r, type);
	for(int i = 0; i < SS_XG_PARAM_COUNT && i < count; i++)
		ss_xg_block_runner_set_parameter(r, i, params[i]);
}
void ss_xg_block_runner_clear(SS_XGBlockRunner *r) {
	if(r->effect && r->effect->clear) r->effect->clear(r->effect);
}
void ss_xg_block_runner_run(SS_XGBlockRunner *r, const float *iL, const float *iR, int n, bool insertionConnection) {
	if(r->effect)
		ss_xg_effect_process(r->effect, iL, iR, r->output_left, r->output_right, n, insertionConnection);
}
void ss_xg_block_runner_insert(SS_XGBlockRunner *r, float *iL, float *iR, int n) {
	ss_xg_block_runner_run(r, iL, iR, n, true);
	memcpy(iL, r->output_left, (size_t)n * sizeof(float));
	memcpy(iR, r->output_right, (size_t)n * sizeof(float));
}
