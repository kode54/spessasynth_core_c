/*
 * effect_block.h
 * The default XG effect block runner: constructs every type of the block at once over
 * one shared DelayMemory, switches the current type (a re-select of the current type
 * does nothing unless its parameters were edited), and runs it into the output buffers.
 * Port of upstream effects/xg/implementation/effect.ts (DefaultXGEffect).
 */
#ifndef SS_XG_DSP_EFFECT_BLOCK_H
#define SS_XG_DSP_EFFECT_BLOCK_H

#include <stdbool.h>
#include <stdint.h>
#include "xg_effect.h"
#include "effect_list.h"
#include "../../dsp/delay_memory.h"

typedef struct SS_XGBlockRunner {
	SS_XGBlock block;
	SS_XGEffect **effects;
	uint32_t *types;
	size_t count;
	SS_XGEffect *fallback, *effect;
	uint32_t default_type, type;
	bool edited;
	float *output_left, *output_right;
	int max_buffer_size;
	double sample_rate;
	SS_DSPDelayMemory memory;
} SS_XGBlockRunner;

void ss_xg_block_runner_init(SS_XGBlockRunner *r, SS_XGBlock block,
                             const SS_XGEffectEntry *entries, size_t count,
                             uint32_t default_type, uint32_t fallback_type,
                             double sample_rate, int max_buffer_size);
void ss_xg_block_runner_free(SS_XGBlockRunner *r);
void ss_xg_block_runner_set_type(SS_XGBlockRunner *r, uint32_t type);
uint32_t ss_xg_block_runner_get_type(const SS_XGBlockRunner *r);
void ss_xg_block_runner_reset(SS_XGBlockRunner *r);
void ss_xg_block_runner_set_parameter(SS_XGBlockRunner *r, int param, int value);
void ss_xg_block_runner_get_snapshot(const SS_XGBlockRunner *r, uint32_t *type, int16_t params[SS_XG_PARAM_COUNT]);
void ss_xg_block_runner_apply_snapshot(SS_XGBlockRunner *r, uint32_t type, const int16_t *params, int count);
void ss_xg_block_runner_clear(SS_XGBlockRunner *r);
void ss_xg_block_runner_run(SS_XGBlockRunner *r, const float *iL, const float *iR, int n, bool insertionConnection);
void ss_xg_block_runner_insert(SS_XGBlockRunner *r, float *iL, float *iR, int n);

#endif /* SS_XG_DSP_EFFECT_BLOCK_H */
