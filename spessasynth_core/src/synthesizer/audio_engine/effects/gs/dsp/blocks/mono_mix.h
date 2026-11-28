/*
 * mono_mix.h
 * The mono input: 0.5 L + 0.5 R, the left one 32 kHz sample late. Port of
 * upstream effects/gs/implementation/dsp/blocks/mono_mix.ts.
 */
#ifndef SS_GS_BLOCKS_MONO_MIX_H
#define SS_GS_BLOCKS_MONO_MIX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "output_lag.h"

typedef struct {
	SS_EFXOutputLag left;
	double skewed_left, skewed_right;
} SS_EFXMonoMix;

void ss_efx_mono_mix_init(SS_EFXMonoMix *m, double sr);
void ss_efx_mono_mix_free(SS_EFXMonoMix *m);
double ss_efx_mono_mix_process(SS_EFXMonoMix *m, double left, double right);
void ss_efx_mono_mix_clear(SS_EFXMonoMix *m);

#endif /* SS_GS_BLOCKS_MONO_MIX_H */
