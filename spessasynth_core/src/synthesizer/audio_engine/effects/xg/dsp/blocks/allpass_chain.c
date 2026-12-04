/*
 * allpass_chain.c
 * Port of upstream effects/xg/implementation/dsp/blocks/allpass_chain.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "allpass_chain.h"
#include "../conversion.h"
#include "../../../dsp/first_order_filter.h"

void ss_xg_sample_lag_init(SS_XGSampleLag *l, double sampleRate) {
	l->a = ss_dsp_allpass_coefficient(1, SS_XG_GRID_RATE / sampleRate);
	l->state = 0;
}
double ss_xg_sample_lag_process(SS_XGSampleLag *l, double x) {
	const double y = l->state - l->a * x;
	const double state = x + l->a * y;
	l->state = fabs(state) < SS_DSP_FLUSH ? 0 : state;
	return y;
}
void ss_xg_sample_lag_clear(SS_XGSampleLag *l) { l->state = 0; }

void ss_xg_allpass_chain_init(SS_XGAllpassChain *c, double sampleRate,
                              unsigned maxStages, unsigned lagsBefore, unsigned lagsAfter) {
	c->scale = SS_XG_GRID_RATE / sampleRate;
	c->lag = ss_dsp_allpass_coefficient(1, c->scale);
	c->maxStages = maxStages;
	c->lagsBefore = lagsBefore;
	c->lagsAfter = lagsAfter;
	c->length = maxStages + lagsBefore + lagsAfter;
	c->taps = (double *)calloc(c->length ? c->length : 1, sizeof(double));
	c->states = (double *)calloc(c->length ? c->length : 1, sizeof(double));
	c->stages = 0; c->swept = 0; c->feedback = 0;
}
void ss_xg_allpass_chain_free(SS_XGAllpassChain *c) {
	free(c->taps); free(c->states);
	c->taps = NULL; c->states = NULL;
}
void ss_xg_allpass_chain_set_stages(SS_XGAllpassChain *c, unsigned stages) {
	const unsigned count = stages > c->maxStages ? c->maxStages : stages;
	if(count == c->stages) return;
	/* Every section from the end of the shorter chain on starts over. */
	const unsigned from = c->lagsBefore + (count < c->stages ? count : c->stages);
	for(unsigned i = from; i < c->length; i++) { c->states[i] = 0; c->taps[i] = 0; }
	c->stages = count;
}
void ss_xg_allpass_chain_set_feedback(SS_XGAllpassChain *c, double gain) { c->feedback = gain; }
void ss_xg_allpass_chain_set_coefficient(SS_XGAllpassChain *c, double oneMinusA) {
	c->swept = ss_dsp_allpass_coefficient(oneMinusA, c->scale);
}
double ss_xg_allpass_chain_process(SS_XGAllpassChain *c, double x) {
	const unsigned first = c->lagsBefore;
	const unsigned end = first + c->stages;
	const unsigned length = end + c->lagsAfter;
	/* Each section is y = s - a x, so the chain is gain*input + offset, solving the loop. */
	double gain = 1, offset = 0;
	for(unsigned i = 0; i < length; i++) {
		const double a = (i >= first && i < end) ? c->swept : c->lag;
		gain *= -a;
		offset = c->states[i] - a * offset;
	}
	const double output = (gain * x + offset) / (1 - gain * c->feedback);
	double y = x + c->feedback * output;
	for(unsigned i = 0; i < length; i++) {
		const double a = (i >= first && i < end) ? c->swept : c->lag;
		const double out = c->states[i] - a * y;
		const double state = y + a * out;
		c->states[i] = fabs(state) < SS_DSP_FLUSH ? 0 : state;
		c->taps[i] = out;
		y = out;
	}
	return y;
}
void ss_xg_allpass_chain_clear(SS_XGAllpassChain *c) {
	memset(c->states, 0, c->length * sizeof(double));
	memset(c->taps, 0, c->length * sizeof(double));
}
