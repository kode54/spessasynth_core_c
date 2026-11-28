/*
 * enhancer.h
 * One channel of the HF enhancer: despite the name it has no nonlinearity,
 * the input gets a copy of itself added, high passed twice (second order in
 * total), so the top end rises with the sensitivity and the mix.  Port of
 * upstream effects/gs/implementation/dsp/blocks/enhancer.ts.
 */
#ifndef SS_GS_BLOCKS_ENHANCER_H
#define SS_GS_BLOCKS_ENHANCER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "first_order_filter.h"

/* The corners of the two high passes in the wet path. */
#define SS_EFX_ENHANCER_HP_A_HZ 6577.0
#define SS_EFX_ENHANCER_HP_B_HZ 7523.0

typedef struct {
	SS_GSFirstOrder dc_blocker, high_a, high_b;
	double wet;
} SS_EFXEnhancer;

void ss_efx_enhancer_init(SS_EFXEnhancer *m, double sr);
/* sensitivity: the gain of the wet path, 1 is 0 dB; mix: its mix gain. */
void ss_efx_enhancer_set(SS_EFXEnhancer *m, double sensitivity, double mix);
double ss_efx_enhancer_process(SS_EFXEnhancer *m, double x);
void ss_efx_enhancer_clear(SS_EFXEnhancer *m);

#endif /* SS_GS_BLOCKS_ENHANCER_H */
