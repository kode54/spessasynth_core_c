/*
 * hrtf_pair.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/hrtf_pair.ts.
 */
#include "hrtf_pair.h"
#include "../hardware.h"

#include <math.h>

void ss_gs_hrtf_pair_init(SS_GS_HRTFPair *p, double sample_rate, SS_GS_HRTFSet set) {
	p->step = sample_rate / SS_GS_HARDWARE_RATE;
	ss_gs_delay_init(&p->near_line, (unsigned)ceil(32 * p->step) + 4);
	ss_gs_delay_init(&p->far_line, (unsigned)ceil(p->step) + 4);
	p->first_set = set;
	p->second_set = set;
	p->weight = 1;
	p->near = p->far = 0;
}

void ss_gs_hrtf_pair_free(SS_GS_HRTFPair *p) {
	ss_gs_delay_free(&p->near_line);
	ss_gs_delay_free(&p->far_line);
}

void ss_gs_hrtf_pair_set_sets(SS_GS_HRTFPair *p, SS_GS_HRTFSet a, SS_GS_HRTFSet b, double weight) {
	p->first_set = a;
	p->second_set = b;
	p->weight = weight;
}

static double tap(SS_GS_HRTFPair *p, double samples) {
	return ss_gs_delay_read_lagrange(&p->near_line, samples * p->step);
}

void ss_gs_hrtf_pair_process(SS_GS_HRTFPair *p, double x) {
	const double w = p->weight;
	const double v = 1.0 - w;
	const SS_GS_HRTFSet *a = &p->first_set;
	const SS_GS_HRTFSet *b = &p->second_set;
	const double n2 = ss_gs_delay_read_lagrange(&p->near_line, 2 * p->step - 1);
	const double n4 = ss_gs_delay_read_lagrange(&p->near_line, 4 * p->step - 1);
	const double f1 = ss_gs_delay_read_lagrange(&p->far_line, p->step - 1);
	const double near =
		(w * a->a + v * b->a) * x +
		(w * a->b2 + v * b->b2) * n2 +
		(w * a->b4 + v * b->b4) * n4;
	ss_gs_delay_write(&p->near_line, (float)near);
	const double far =
		(w * a->f + v * b->f) * f1 +
		w * (a->g * tap(p, a->d1) + a->h * tap(p, a->d2)) +
		v * (b->g * tap(p, b->d1) + b->h * tap(p, b->d2));
	ss_gs_delay_write(&p->far_line, (float)far);
	p->near = near;
	p->far = far;
}

void ss_gs_hrtf_pair_clear(SS_GS_HRTFPair *p) {
	ss_gs_delay_clear(&p->near_line);
	ss_gs_delay_clear(&p->far_line);
	p->near = p->far = 0;
}
