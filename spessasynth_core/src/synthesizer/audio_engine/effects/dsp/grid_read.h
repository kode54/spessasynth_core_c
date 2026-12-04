/*
 * grid_read.h
 * A read on the grid of a hardware's rate: whole grid samples read directly,
 * between them linear like the hardware's. Its delay is base + depth*position +
 * depth2*position2 grid samples; the two grid points are FixedReads that trade
 * places as the read crosses a grid sample. Port of upstream effects/dsp/grid_read.ts.
 */
#ifndef SS_DSP_GRID_READ_H
#define SS_DSP_GRID_READ_H

#include <stdbool.h>
#include "fixed_read.h"

typedef struct {
	double step;       /* one grid sample in host samples */
	int offset;        /* host samples taken off both points */
	double base, depth, depth2;
	bool still;        /* sits on one grid sample */
	double at;         /* grid sample of the first point; NaN before the first read */
	SS_DSPFixedRead first, second;
} SS_DSPGridRead;

void ss_dsp_grid_init(SS_DSPGridRead *g, double step, int offset, bool bandLimited);
void ss_dsp_grid_set(SS_DSPGridRead *g, double base, double depth, double depth2);
double ss_dsp_grid_read(SS_DSPGridRead *g, const SS_DSPDelay *line, double position, double position2);

#endif /* SS_DSP_GRID_READ_H */
