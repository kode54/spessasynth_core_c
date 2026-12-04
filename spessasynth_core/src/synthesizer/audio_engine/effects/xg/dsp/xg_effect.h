/*
 * xg_effect.h
 * The base of every XG effect type (MU2000 rewrite). Holds the 16 parameters clamped
 * to the type's ranges, its defaults, the Dry/Wet law and gains; a type implements
 * update (parameters -> block settings), render and clear. All types of a block share
 * one DelayMemory. Port of upstream effects/xg/implementation/dsp/xg_effect.ts.
 *
 * This is the new internal base; the legacy SS_XGEffectProcessor (public dsp/xg_effect.h)
 * stays until the rewrite is wired in and the old types removed.
 */
#ifndef SS_XG_DSP_XG_EFFECT_H
#define SS_XG_DSP_XG_EFFECT_H

#include <stdbool.h>
#include <stdint.h>
#include "enums.h"
#include "../../dsp/delay_memory.h"

#define SS_XG_PARAM_COUNT 16
#define SS_XG_DRY_WET 9   /* parameter 10, 0-based */

/* A parameter's clamp range; an array terminated by param < 0. Unlisted params span 0-127. */
typedef struct { int param; int16_t low, high; } SS_XGParamRange;

typedef struct SS_XGEffect {
	uint32_t type;
	double sample_rate;
	SS_XGBlock block;
	bool variation;          /* variation/insertion blocks can run the insertion connection */
	int16_t parameters[SS_XG_PARAM_COUNT];
	const int16_t *defaults;          /* 16 values the type loads with */
	const SS_XGParamRange *ranges;    /* terminated by param < 0 */
	SS_XGMixLaw mix_law;
	double dry, wet;
	bool insertion_connection;
	SS_DSPDelayMemory *memory;
	void (*update)(struct SS_XGEffect *self);
	void (*render)(struct SS_XGEffect *self, const float *iL, const float *iR,
	               float *oL, float *oR, int n);
	void (*clear)(struct SS_XGEffect *self);
	void (*destroy)(struct SS_XGEffect *self);
} SS_XGEffect;

/* Sets the common fields and rewinds the shared memory; the type then sets its vtable,
 * defaults, ranges and mix law, and calls reset. */
void ss_xg_effect_init(SS_XGEffect *e, double sampleRate, SS_DSPDelayMemory *memory, SS_XGBlock block);
void ss_xg_effect_reset(SS_XGEffect *e);
/* Returns whether the value changed (an edit). */
bool ss_xg_effect_set_parameter(SS_XGEffect *e, int param, int value);
void ss_xg_effect_get_snapshot(const SS_XGEffect *e, int16_t out[SS_XG_PARAM_COUNT]);
void ss_xg_effect_process(SS_XGEffect *e, const float *iL, const float *iR,
                          float *oL, float *oR, int n, bool insertionConnection);
/* Sets the Dry/Wet gains then the type's blocks. */
void ss_xg_effect_apply(SS_XGEffect *e);

/* A type constructor: all types of one block share the memory. */
typedef SS_XGEffect *(*SS_XGEffectCreate)(double sampleRate, SS_DSPDelayMemory *memory, SS_XGBlock block);

#endif /* SS_XG_DSP_XG_EFFECT_H */
