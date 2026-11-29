/*
 * reverb_effect.h
 * The shared wrapper of the two reverb types: `L+R -> reverb`, then per side
 * the balance and the 2-band EQ.  The level goes in with the balance, in
 * front of the EQ (not the shared StereoOutput, which applies it after).  The
 * concrete types (Reverb, Gate Reverb) own their reverb block and reach it
 * through the function pointers below.  Port of upstream
 * effects/gs/implementation/dsp/effects/reverb_effect.ts.
 */
#ifndef SS_GS_EFFECTS_REVERB_EFFECT_H
#define SS_GS_EFFECTS_REVERB_EFFECT_H

#include "../insertion_internal.h"
#include "../blocks/mono_mix.h"
#include "../blocks/shelf_eq.h"

/* The reverb block's output, the leading members of both blocks. */
typedef struct { double left, right; } SS_GSReverbIO;

typedef struct SS_ReverbFX SS_ReverbFX;
struct SS_ReverbFX {
	SS_InsertionProcessor base;
	/** The type's 20 default parameters, applied by reset. */
	const uint8_t *defaults;
	uint8_t parameters[20];
	/** The largest valid value of each parameter (127 unless the type limits it). */
	uint8_t param_max[20];
	int8_t control[2];
	SS_EFXMonoMix mix;
	SS_EFXShelfEQ shelvesL, shelvesR;
	/** The balance gains with the level in them. */
	double dry, wet, wetGain;
	/** The type's reverb block (SS_GSReverb or SS_GSGateReverb). */
	void *reverb;
	void (*rev_process)(void *, double);
	void (*rev_clear)(void *);
	void (*rev_free)(void *);
	/** Applies the type's parameters to the reverb block. */
	void (*update)(SS_ReverbFX *);
};

/** Wires the shared vtable and blocks.  The caller then attaches its reverb
 *  block and calls base.reset. */
void ss_efx_reverb_effect_init(SS_ReverbFX *e, uint32_t type, uint32_t sample_rate,
                               const uint8_t *defaults, double wetGain);
/** Sets the balance and the 2-band EQ (parameters 17 and 18). */
void ss_efx_reverb_effect_set_output(SS_ReverbFX *e, int balance, double gain);
/** The level and time go in through a control source like the balance. */
int ss_efx_reverb_controlled(const SS_ReverbFX *e, int source, int parameter);
/** The vtable free: frees the shared blocks, the type's reverb block and the
 *  effect itself (the reverb block must be the first member of the type's
 *  struct when embedded, or heap allocated). */
void ss_efx_reverb_effect_free(SS_InsertionProcessor *self);

#endif /* SS_GS_EFFECTS_REVERB_EFFECT_H */
