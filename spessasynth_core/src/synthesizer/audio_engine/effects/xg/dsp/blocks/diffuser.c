/*
 * diffuser.c
 * Port of upstream effects/xg/implementation/dsp/blocks/diffuser.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>

#include "diffuser.h"
#include "../conversion.h"
#include "../../../dsp/first_order_filter.h"

void ss_xg_diffuser_init(SS_XGDiffuser *d, double sampleRate, SS_DSPDelayMemory *memory,
                         unsigned maxDelay, bool bandLimited) {
	d->step = sampleRate / SS_XG_GRID_RATE;
	d->fadeStep = 1 / (SS_DSP_FADE_SECONDS * sampleRate);
	d->line = ss_dsp_delay_memory_line(memory, (unsigned)ceil(maxDelay * d->step) + 2);
	ss_dsp_faded_init(&d->read, d->line, sampleRate, bandLimited);
	d->gain = 0; d->on = false; d->weight = -1;
}
void ss_xg_diffuser_set(SS_XGDiffuser *d, double samples, double gain, bool on) {
	d->gain = gain;
	if(on) {
		/* Off, the line was not written, so it starts empty. */
		if(!d->on && d->weight == 0) ss_dsp_delay_clear(d->line);
		/* The read comes before the line's write, so one host sample less. */
		ss_dsp_faded_set(&d->read, fmax(1, samples) * d->step - 1);
	}
	d->on = on;
}
static double diffuser_run(SS_XGDiffuser *d, double x) {
	const double dd = ss_dsp_faded_read(&d->read);
	double w = x + d->gain * dd;
	if(fabs(w) < SS_DSP_FLUSH) w = 0;
	ss_dsp_delay_write(d->line, (float)w);
	return dd - d->gain * w;
}
static double diffuser_fade(SS_XGDiffuser *d, double x) {
	if(d->weight < 0) {
		d->weight = d->on ? 1 : 0;
		return d->on ? diffuser_run(d, x) : x;
	}
	const double step = d->on ? d->fadeStep : -d->fadeStep;
	d->weight = fmax(0, fmin(1, d->weight + step));
	return x + d->weight * (diffuser_run(d, x) - x);
}
double ss_xg_diffuser_process(SS_XGDiffuser *d, double x) {
	if(d->weight == 1 && d->on) return diffuser_run(d, x);
	if(d->weight == 0 && !d->on) return x;
	return diffuser_fade(d, x);
}
void ss_xg_diffuser_clear(SS_XGDiffuser *d) {
	ss_dsp_delay_clear(d->line);
	d->weight = -1;
}
