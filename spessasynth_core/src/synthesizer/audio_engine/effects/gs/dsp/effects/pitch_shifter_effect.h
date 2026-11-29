/*
 * pitch_shifter_effect.h
 * The shared wrapper of the two pitch shifter types: the mono input into a
 * PitchShifter, each voice panned into the left (early) and right (line)
 * outputs, then the balance and the 2-band EQ.  The left output takes the
 * voices one 32 kHz sample ahead of the right (the shared stage's timing).
 * The concrete types (2Voice, Fb) own the voice setup through update().
 * Port of upstream
 * effects/gs/implementation/dsp/effects/pitch_shifter_effect.ts.
 */
#ifndef SS_GS_EFFECTS_PITCH_SHIFTER_EFFECT_H
#define SS_GS_EFFECTS_PITCH_SHIFTER_EFFECT_H

#include "../insertion_internal.h"
#include "../blocks/mono_mix.h"
#include "../blocks/pitch_shifter.h"
#include "../blocks/stereo_output.h"

typedef struct SS_PitchShifterFX SS_PitchShifterFX;
struct SS_PitchShifterFX {
	SS_InsertionProcessor base;
	/** The type's 20 default parameters, applied by reset. */
	const uint8_t *defaults;
	uint8_t parameters[20];
	/** The largest valid value of each parameter (127 unless the type limits it). */
	uint8_t param_max[20];
	/** The smallest valid value of each parameter (0 unless the type sets it). */
	uint8_t param_min[20];
	/** The fine pitch parameters (0-19), clamped to 14-114 at the write. */
	int fine_parameters[2];
	int8_t control[2];
	/** Each voice's gain into the left and right outputs. */
	double gainsL[2], gainsR[2];
	/** The mono input's gain into the line (Fb's 127/128, 2Voice's doubled). */
	double inputGain;
	SS_EFXMonoMix mix;
	SS_GSPitchShifter shifter;
	SS_GSStereoOutput out;
	/** Applies the type's parameters to the shifter and the gains. */
	void (*update)(SS_PitchShifterFX *);
};

/** Wires the shared vtable and blocks; voices is 1 or 2.  The caller then
 *  sets the type's limits, minimums, fine parameters, input gain and update,
 *  and calls base.reset. */
void ss_efx_pitch_shifter_effect_init(SS_PitchShifterFX *e, uint32_t type,
	uint32_t sample_rate, const uint8_t *defaults, unsigned voices);
/** A parameter with an EFX control source's offset added, clamped 0-127. */
int ss_efx_pitch_shifter_controlled(const SS_PitchShifterFX *e, int source,
	int parameter);
/** The vtable free: frees the blocks and the effect itself. */
void ss_efx_pitch_shifter_effect_free(SS_InsertionProcessor *self);

#endif /* SS_GS_EFFECTS_PITCH_SHIFTER_EFFECT_H */
