/*
 * three_d.h
 * The shared stage of 3D Auto and 3D Manual: `L+R -> positioner -> output mode`,
 * the right output one 32 kHz sample late.  Port of upstream
 * effects/gs/implementation/dsp/effects/three_d.ts.
 */
#ifndef SS_GS_EFFECTS_THREE_D_H
#define SS_GS_EFFECTS_THREE_D_H

#include <stdbool.h>
#include <stdint.h>

#include "../blocks/mono_mix.h"
#include "../blocks/output_lag.h"
#include "../blocks/output_mode_3d.h"
#include "../blocks/positioner_3d.h"
#include "../insertion_internal.h"

typedef struct SS_ThreeDFX SS_ThreeDFX;

struct SS_ThreeDFX {
	SS_InsertionProcessor base;
	double sample_rate;
	const uint8_t *defaults;
	uint8_t parameters[20];
	uint8_t param_max[20];
	int8_t control[2];
	bool resetting;
	SS_EFXMonoMix mix;
	SS_GS_Positioner3D positioner;
	SS_GS_OutputMode3D output;
	SS_EFXOutputLag lag;
	double gain;
	/* The type applies its parameters. */
	void (*update)(SS_ThreeDFX *self);
};

/** Sets the vtable, the parameters and the blocks.  The type's constructor
 *  finishes (its extra settings, then reset). */
bool ss_three_d_init(SS_ThreeDFX *e, uint32_t type, uint32_t sample_rate,
		     const uint8_t *defaults, void (*update)(SS_ThreeDFX *));
/** A control-scaled parameter, clamped to the byte range. */
int ss_three_d_controlled(const SS_ThreeDFX *e, int source, int parameter);

#endif /* SS_GS_EFFECTS_THREE_D_H */
