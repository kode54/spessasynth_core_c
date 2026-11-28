/*
 * amp_simulator.h
 * The guitar amp simulator: a first order low shelf, a resonant high pass,
 * a cabinet biquad, a resonant low pass and (3 Stack only) a short cabinet
 * echo. The amp keeps running while switched off, so switching it on does
 * not click; the caller switches its output. Port of upstream
 * effects/gs/implementation/dsp/blocks/amp_simulator.ts.
 */
#ifndef SS_GS_BLOCKS_AMP_SIMULATOR_H
#define SS_GS_BLOCKS_AMP_SIMULATOR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "first_order_filter.h"
#include "biquad.h"
#include "delay_line.h"

typedef struct {
	SS_GSFirstOrder shelf;
	SS_EFXBiquad highPass, cabinet, lowPass;
	SS_GSDelay comb;
	double combDelay, gain, echo;
} SS_EFXAmpSim;

void ss_efx_amp_sim_init(SS_EFXAmpSim *a, double sr);
void ss_efx_amp_sim_free(SS_EFXAmpSim *a);
void ss_efx_amp_sim_set_type(SS_EFXAmpSim *a, int type); /* 0-3 */
double ss_efx_amp_sim_process(SS_EFXAmpSim *a, double x);
void ss_efx_amp_sim_clear(SS_EFXAmpSim *a);

#endif /* SS_GS_BLOCKS_AMP_SIMULATOR_H */
