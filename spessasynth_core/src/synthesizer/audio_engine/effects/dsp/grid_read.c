/*
 * grid_read.c
 * Port of upstream effects/dsp/grid_read.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>

#include "grid_read.h"

void ss_dsp_grid_init(SS_DSPGridRead *g, double step, int offset, bool bandLimited) {
	g->step = step; g->offset = offset;
	g->base = 0; g->depth = 0; g->depth2 = 0;
	g->still = false; g->at = NAN;
	ss_dsp_fixed_init(&g->first, bandLimited);
	ss_dsp_fixed_init(&g->second, bandLimited);
}
static void grid_move(SS_DSPGridRead *g, double whole) {
	const double old_at = g->at;
	g->at = whole;
	/* A point newer than the newest sample reads that sample. */
	const double near = fmax(0, whole * g->step - g->offset);
	const double far = fmax(0, (whole + 1) * g->step - g->offset);
	if(whole == old_at + 1) {
		/* The second point becomes the first; the old first (now second) takes far. */
		const SS_DSPFixedRead tmp = g->first; g->first = g->second; g->second = tmp;
		ss_dsp_fixed_set(&g->second, far);
	} else if(whole == old_at - 1) {
		/* The first point becomes the second; the old second (now first) takes near. */
		const SS_DSPFixedRead tmp = g->first; g->first = g->second; g->second = tmp;
		ss_dsp_fixed_set(&g->first, near);
	} else {
		ss_dsp_fixed_set(&g->first, near);
		ss_dsp_fixed_set(&g->second, far);
	}
}
void ss_dsp_grid_set(SS_DSPGridRead *g, double base, double depth, double depth2) {
	g->base = base; g->depth = depth; g->depth2 = depth2;
	g->still = (depth == 0 && depth2 == 0 && floor(base) == base);
	if(g->still && base != g->at) grid_move(g, base);
}
double ss_dsp_grid_read(SS_DSPGridRead *g, const SS_DSPDelay *line, double position, double position2) {
	if(g->still) return ss_dsp_fixed_read(&g->first, line);
	const double delay = g->base + g->depth * position + g->depth2 * position2;
	const double whole = floor(delay);
	if(whole != g->at) grid_move(g, whole);
	const double y = ss_dsp_fixed_read(&g->first, line);
	const double fraction = delay - whole;
	if(fraction == 0) return y;
	return y + fraction * (ss_dsp_fixed_read(&g->second, line) - y);
}
