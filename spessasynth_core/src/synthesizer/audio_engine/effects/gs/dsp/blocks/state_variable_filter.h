/*
 * state_variable_filter.h
 * The amp simulators' resonant band pass: the hardware's 32 kHz Chamberlin
 * filter turned back into its analog prototype and designed again at the
 * host rate. Both read the biquad's sample rate. Port of upstream
 * effects/gs/implementation/dsp/blocks/state_variable_filter.ts.
 */
#ifndef SS_GS_BLOCKS_STATE_VARIABLE_FILTER_H
#define SS_GS_BLOCKS_STATE_VARIABLE_FILTER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "biquad.h"

void ss_efx_svf_highpass(SS_EFXBiquad *b, double freq, double q);
void ss_efx_svf_lowpass(SS_EFXBiquad *b, double freq, double q);

#endif /* SS_GS_BLOCKS_STATE_VARIABLE_FILTER_H */
