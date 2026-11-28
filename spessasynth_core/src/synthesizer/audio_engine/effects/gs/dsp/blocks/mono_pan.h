/*
 * mono_pan.h
 * The panned mono output: the right one 32 kHz sample after the left. Port
 * of upstream effects/gs/implementation/dsp/blocks/mono_pan.ts.
 */
#ifndef SS_GS_BLOCKS_MONO_PAN_H
#define SS_GS_BLOCKS_MONO_PAN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "output_lag.h"

typedef struct {
	SS_EFXOutputLag lag;
	double left, right, gain_l, gain_r;
} SS_EFXMonoPan;

void ss_efx_mono_pan_init(SS_EFXMonoPan *p, double sr);
void ss_efx_mono_pan_free(SS_EFXMonoPan *p);
void ss_efx_mono_pan_set(SS_EFXMonoPan *p, int pan, double gain);
void ss_efx_mono_pan_process(SS_EFXMonoPan *p, double x);
void ss_efx_mono_pan_clear(SS_EFXMonoPan *p);

#endif /* SS_GS_BLOCKS_MONO_PAN_H */
