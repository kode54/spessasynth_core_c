/*
 * biquad.h
 * The GS second order section. Post-refactor this is the shared topology-preserving
 * SVF (effects/dsp/svf_section); the GS name and API are kept as a thin wrapper so the
 * GS filter consumers (peaking band, shelves, wah, amp simulators, phaser) use it unchanged.
 * Port of upstream effects/gs/implementation/dsp/blocks (biquad.ts removed in favor of SVFSection).
 */
#ifndef SS_GS_BLOCKS_BIQUAD_H
#define SS_GS_BLOCKS_BIQUAD_H

#include "../../../dsp/svf_section.h"

typedef struct {
	SS_DSPSVF svf;
	double sr;
} SS_EFXBiquad;

void ss_efx_biquad_init(SS_EFXBiquad *b, double sr);
void ss_efx_biquad_off(SS_EFXBiquad *b);
void ss_efx_biquad_peaking(SS_EFXBiquad *b, double freq, double q, double gainDb);
void ss_efx_biquad_pole_zero(SS_EFXBiquad *b, double pole, double poleQ, double zero, double zeroQ);
void ss_efx_biquad_analog(SS_EFXBiquad *b, double n2, double n1, double n0, double d2, double d1, double d0);
double ss_efx_biquad_process(SS_EFXBiquad *b, double x);
void ss_efx_biquad_clear(SS_EFXBiquad *b);

#endif /* SS_GS_BLOCKS_BIQUAD_H */
