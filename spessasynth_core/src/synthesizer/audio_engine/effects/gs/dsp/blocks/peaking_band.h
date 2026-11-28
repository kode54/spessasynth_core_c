/*
 * peaking_band.h
 * A constant-Q peaking band of the hardware EQs. Port of upstream
 * effects/gs/implementation/dsp/blocks/peaking_band.ts.
 */
#ifndef SS_GS_BLOCKS_PEAKING_BAND_H
#define SS_GS_BLOCKS_PEAKING_BAND_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "biquad.h"

typedef struct { SS_EFXBiquad biquad; } SS_EFXPeaking;

void ss_efx_peaking_init(SS_EFXPeaking *p, double sr);
void ss_efx_peaking_set(SS_EFXPeaking *p, double freq, double lowerEdge, double gainDb);
void ss_efx_peaking_entry(SS_EFXPeaking *p, int table, int q, int gain);
void ss_efx_peaking_parameters(SS_EFXPeaking *p, int frequency, int q, int gain);
double ss_efx_peaking_process(SS_EFXPeaking *p, double x);
void ss_efx_peaking_clear(SS_EFXPeaking *p);

#endif /* SS_GS_BLOCKS_PEAKING_BAND_H */
