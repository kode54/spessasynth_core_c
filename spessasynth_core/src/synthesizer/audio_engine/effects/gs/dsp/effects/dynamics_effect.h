/*
 * dynamics_effect.h
 * The shared wrapper of the saturating dynamics types: `L+R -> dynamics ->
 * EQ -> pan`.  Parameters 17 low gain, 18 high gain, 19 pan, 20 level; EFX
 * control source 1 modulates the pan, source 2 the level.  The concrete types
 * (Compressor, Limiter) own their dynamics block and reach it through the
 * function pointers below.  Port of upstream
 * effects/gs/implementation/dsp/effects/dynamics_effect.ts.
 */
#ifndef SS_GS_EFFECTS_DYNAMICS_EFFECT_H
#define SS_GS_EFFECTS_DYNAMICS_EFFECT_H

#include "../insertion_internal.h"
#include "../blocks/dynamics.h"
#include "../blocks/mono_mix.h"
#include "../blocks/mono_pan.h"
#include "../blocks/shelf_eq.h"

/* The post gains (0, +6, +12 and +18 dB, the last one is 2 x 127/32). */
#define SS_EFX_POST_GAIN_COUNT 4
extern const double SS_EFX_POST_GAINS[SS_EFX_POST_GAIN_COUNT];

typedef struct {
	SS_InsertionProcessor base;
	/** The type's 20 default parameters, applied by reset. */
	const uint8_t *defaults;
	uint8_t parameters[20];
	/** The largest valid value of each parameter (127 unless the type limits it). */
	uint8_t param_max[20];
	int8_t control[2];
	SS_EFXMonoMix mix;
	SS_EFXShelfEQ shelves;
	SS_EFXMonoPan pan;
	/** The fixed gain in front of the post gain. */
	double preGain;
	/** The type's dynamics block (SS_EFXCompressor or SS_EFXLimiter). */
	void *dynamics;
	double (*dyn_process)(void *, double);
	void (*dyn_clear)(void *);
	/** Applies the type's parameters to the dynamics block; returns the post
	 *  gain index (0-3). */
	int (*dyn_update)(void *, const uint8_t *);
	void (*dyn_free)(void *);
} SS_DynamicsFX;

/** Wires the shared vtable and blocks.  The caller then attaches its dynamics
 *  block and calls base.reset. */
void ss_efx_dynamics_effect_init(SS_DynamicsFX *e, uint32_t type, uint32_t sample_rate,
                                 const uint8_t *defaults, double preGain);
/** The vtable free: frees the shared blocks, the type's dynamics block and
 *  the effect itself (the dynamics block must be the caller's first member's
 *  first member when embedded, or heap allocated). */
void ss_efx_dynamics_effect_free(SS_InsertionProcessor *self);

#endif /* SS_GS_EFFECTS_DYNAMICS_EFFECT_H */
