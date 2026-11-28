/*
 * output_lag.h
 * A fixed delay of whole 32 kHz samples; a Thiran allpass gives the fraction
 * at rates that are not a multiple of 32 kHz. Port of upstream
 * effects/gs/implementation/dsp/blocks/output_lag.ts.
 */
#ifndef SS_GS_BLOCKS_OUTPUT_LAG_H
#define SS_GS_BLOCKS_OUTPUT_LAG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "delay_line.h"

typedef struct {
	SS_GSDelay line;
	bool use_line;
	int whole, order;
	double *a, *inputs, *outputs;
} SS_EFXOutputLag;

void ss_efx_lag_init(SS_EFXOutputLag *l, double sr, int samples);
void ss_efx_lag_free(SS_EFXOutputLag *l);
double ss_efx_lag_process(SS_EFXOutputLag *l, double x);
void ss_efx_lag_clear(SS_EFXOutputLag *l);

#endif /* SS_GS_BLOCKS_OUTPUT_LAG_H */
