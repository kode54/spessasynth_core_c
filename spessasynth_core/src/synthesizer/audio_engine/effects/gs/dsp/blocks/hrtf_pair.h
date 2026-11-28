/*
 * hrtf_pair.h
 * One direction of the 3D model: the near ear `N = a x + b2 N[62.5 us] + b4 N[125 us]`
 * and the far ear `F = f F[31.25 us] + g N[d1] + h N[d2]`, the near signal delayed by
 * two taps through a one-pole.  Port of upstream
 * effects/gs/implementation/dsp/blocks/hrtf_pair.ts.
 */
#ifndef SS_GS_BLOCKS_HRTF_PAIR_H
#define SS_GS_BLOCKS_HRTF_PAIR_H

#include <stdbool.h>

#include "delay_line.h"

typedef struct {
	double a, b2, b4, f, g, d1, h, d2;
} SS_GS_HRTFSet;

typedef struct {
	double near, far;
	SS_GSDelay near_line, far_line;
	double step;
	SS_GS_HRTFSet first_set, second_set;
	double weight;
} SS_GS_HRTFPair;

void ss_gs_hrtf_pair_init(SS_GS_HRTFPair *p, double sample_rate, SS_GS_HRTFSet set);
void ss_gs_hrtf_pair_free(SS_GS_HRTFPair *p);
void ss_gs_hrtf_pair_set_sets(SS_GS_HRTFPair *p, SS_GS_HRTFSet a, SS_GS_HRTFSet b, double weight);
void ss_gs_hrtf_pair_process(SS_GS_HRTFPair *p, double x);
void ss_gs_hrtf_pair_clear(SS_GS_HRTFPair *p);

#endif /* SS_GS_BLOCKS_HRTF_PAIR_H */
