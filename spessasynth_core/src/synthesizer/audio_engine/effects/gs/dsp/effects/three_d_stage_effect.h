/*
 * three_d_stage_effect.h
 * The shared stage of 3D Chorus and 3D Delay: a mono effect whose left and
 * right parts go through the 3D stage (at left and right 90 degrees), then
 * the balance and the EQ.  Parameter 15 is the output (speaker, phones), EFX
 * control source 2 modulates the balance.
 *
 * The shared stage reads the left input one 32 kHz sample late, so the left
 * output hears the effect one sample earlier than the right one: the left
 * output comes from a second 3D stage fed by reads one sample earlier.  Port
 * of upstream effects/gs/implementation/dsp/effects/three_d_stage_effect.ts.
 */
#ifndef SS_GS_EFFECTS_THREE_D_STAGE_EFFECT_H
#define SS_GS_EFFECTS_THREE_D_STAGE_EFFECT_H

#include <stdbool.h>
#include <stdint.h>

#include "../blocks/crosstalk_3d.h"
#include "../blocks/mono_mix.h"
#include "../blocks/stereo_output.h"
#include "../insertion_internal.h"

typedef struct SS_ThreeDStageFX SS_ThreeDStageFX;

struct SS_ThreeDStageFX {
	SS_InsertionProcessor base;
	double sample_rate;
	const uint8_t *defaults;
	uint8_t parameters[20];
	uint8_t param_max[20];
	int8_t control[2];
	SS_EFXMonoMix mix;
	SS_GS_Crosstalk3D stage_l, stage_r;
	SS_GSStereoOutput output;
	/* The type applies its parameters. */
	void (*update)(SS_ThreeDStageFX *self);
};

/** Sets the vtable, the parameters and the blocks.  The type's constructor
 *  adds its own blocks, its process and its free, then calls reset (the
 *  abstract stage has no process of its own). */
bool ss_three_d_stage_init(SS_ThreeDStageFX *e, uint32_t type, uint32_t sample_rate,
	const uint8_t *defaults, void (*update)(SS_ThreeDStageFX *));
/** Frees the shared blocks and this struct.  A type's own free releases what
 *  it allocated first and then calls this: its struct must start with this one,
 *  so the pointer is the allocation. */
void ss_three_d_stage_free(SS_ThreeDStageFX *e);
/** Brings the shared blocks to rest.  A type's reset clears its own blocks too,
 *  so it overrides reset as well as process and free. */
void ss_three_d_stage_clear(SS_ThreeDStageFX *e);
/** The output mode of both stages, then the balance, the EQ and the level. */
void ss_three_d_stage_apply(SS_ThreeDStageFX *e);
/** A control-scaled parameter, clamped to the byte range. */
int ss_three_d_stage_controlled(const SS_ThreeDStageFX *e, int source, int parameter);

#endif /* SS_GS_EFFECTS_THREE_D_STAGE_EFFECT_H */
