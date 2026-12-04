/*
 * fixed_read.c
 * Port of upstream effects/dsp/fixed_read.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>

#include "fixed_read.h"
#include "first_order_filter.h"

static void near_set(SS_DSPNearRead *n, double delay) {
	const double whole = floor(delay);
	if(whole >= 3) { n->first = (unsigned)whole - 3; n->points = 8; }
	else if(whole >= 1) { n->first = (unsigned)whole - 1; n->points = 4; }
	else { n->first = 0; n->points = 3; }
	const double t = fmax(0, delay - n->first);
	for(unsigned j = 0; j < n->points; j++) {
		double w = 1;
		for(unsigned m = 0; m < n->points; m++)
			if(m != j) w *= (t - (double)m) / ((double)j - (double)m);
		n->weights[j] = w;
	}
}
static double near_read(const SS_DSPNearRead *n, const SS_DSPDelay *line) {
	double y = 0;
	for(unsigned j = 0; j < n->points; j++)
		y += n->weights[j] * ss_dsp_delay_read(line, n->first + j);
	return y;
}

void ss_dsp_fixed_init(SS_DSPFixedRead *r, bool bandLimited) {
	r->has_near = bandLimited;
	r->whole = true; r->at = 0; r->row = -1;
	r->eta = 0; r->delay = 0; r->state = 0; r->next = -1;
}
void ss_dsp_fixed_set(SS_DSPFixedRead *r, double delay) {
	r->next = -1;
	r->row = -1;
	const double floor_d = floor(delay);
	r->whole = (floor_d == delay);
	if(r->whole) {
		r->at = (unsigned)floor_d;
	} else if(r->has_near) {
		if(floor_d >= SS_DSP_SINC_NEWER) {
			r->at = (unsigned)floor_d - SS_DSP_SINC_NEWER;
			r->row = (int)ss_dsp_sinc_row(delay - floor_d);
		} else {
			near_set(&r->near, delay);
		}
	} else if(delay < 0.25) {
		r->whole = true;
		r->at = 0;
	} else {
		r->delay = fmax(0.5, delay);
		r->at = (unsigned)floor(r->delay - 0.5);
		const double fraction = r->delay - r->at;
		r->eta = (1 - fraction) / (1 + fraction);
	}
}
static double read_other(SS_DSPFixedRead *r, const SS_DSPDelay *line) {
	if(r->has_near) return near_read(&r->near, line);
	if((int32_t)line->written != r->next) {
		/* After a new delay, a cleared line or a pause, start from the linear read. */
		r->state = ss_dsp_delay_read_linear(line, r->delay + 1);
	}
	r->next = (int32_t)((line->written + 1) & SS_DSP_WRITTEN_MASK);
	const double y = ss_dsp_delay_read(line, r->at + 1) +
		r->eta * (ss_dsp_delay_read(line, r->at) - r->state);
	r->state = fabs(y) < SS_DSP_FLUSH ? 0 : y;
	return y;
}
double ss_dsp_fixed_read(SS_DSPFixedRead *r, const SS_DSPDelay *line) {
	if(r->whole) return ss_dsp_delay_read(line, r->at);
	return r->row >= 0
		? ss_dsp_delay_read_sinc_row(line, r->at, (unsigned)r->row)
		: read_other(r, line);
}
