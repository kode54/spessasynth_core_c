/*
 * bass_amp_simulator.h
 * Bass Multi's amp simulator: a first order high pass, a resonant high pass
 * and a resonant low pass (each Q 4 or more), so a boost at the bottom and
 * the top of the bass range. The amp keeps running while switched off, so
 * switching it on does not click; the caller switches its output. Port of
 * upstream effects/gs/implementation/dsp/blocks/bass_amp_simulator.ts.
 */
#ifndef SS_GS_BLOCKS_BASS_AMP_SIMULATOR_H
#define SS_GS_BLOCKS_BASS_AMP_SIMULATOR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "first_order_filter.h"
#include "biquad.h"

typedef struct {
	SS_GSFirstOrder highPass;
	SS_EFXBiquad resonantHighPass, lowPass;
	double gain;
} SS_EFXBassAmpSim;

void ss_efx_bass_amp_sim_init(SS_EFXBassAmpSim *a, double sr);
/** @param type The amp (0-2). */
void ss_efx_bass_amp_sim_set_type(SS_EFXBassAmpSim *a, int type);
double ss_efx_bass_amp_sim_process(SS_EFXBassAmpSim *a, double x);
void ss_efx_bass_amp_sim_clear(SS_EFXBassAmpSim *a);

#endif /* SS_GS_BLOCKS_BASS_AMP_SIMULATOR_H */
