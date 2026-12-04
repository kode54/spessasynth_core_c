/*
 * fixed_read.h
 * A read at a fixed delay, flat in level between samples: a first order Thiran
 * all-pass (cheap) or a band-limited sinc read (exact in phase, for coherent reads
 * and strong loops), with a Lagrange NearRead close to the newest sample.
 * Port of upstream effects/dsp/fixed_read.ts.
 */
#ifndef SS_DSP_FIXED_READ_H
#define SS_DSP_FIXED_READ_H

#include <stdbool.h>
#include <stdint.h>
#include "delay_line.h"

typedef struct {
	unsigned first, points;
	double weights[8];
} SS_DSPNearRead;

typedef struct {
	bool has_near;
	SS_DSPNearRead near;
	bool whole;
	unsigned at;
	int row;            /* sinc row, or -1 for another read */
	double eta, delay, state;
	int32_t next;       /* line written at the next read if no sample missed; -1 init */
} SS_DSPFixedRead;

void ss_dsp_fixed_init(SS_DSPFixedRead *r, bool bandLimited);
void ss_dsp_fixed_set(SS_DSPFixedRead *r, double delay);
double ss_dsp_fixed_read(SS_DSPFixedRead *r, const SS_DSPDelay *line);

#endif /* SS_DSP_FIXED_READ_H */
