/*
 * oversampler.c
 * Port of upstream effects/dsp/oversampler.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <string.h>

#include "oversampler.h"
#include "kaiser.h"

#define CENTER ((SS_DSP_OS_TAPS - 1) / 2)
#define KAISER_BETA 8

void ss_dsp_oversampler_init(SS_DSPOversampler *o) {
	for(int i = 0; i < SS_DSP_OS_TAPS; i++) {
		const double t = (i - CENTER) / 2.0;
		const double sinc = t == 0 ? 1 : sin(M_PI * t) / (M_PI * t);
		o->taps[i] = 0.5 * sinc * ss_dsp_kaiser((double)(i - CENTER) / CENTER, KAISER_BETA);
	}
	memset(o->input, 0, sizeof(o->input));
	memset(o->doubled, 0, sizeof(o->doubled));
	o->first = 0; o->second = 0;
}
void ss_dsp_oversampler_up(SS_DSPOversampler *o, double x) {
	memmove(o->input + 1, o->input, (SS_DSP_OS_TAPS - 1) * sizeof(double));
	o->input[0] = x;
	/* Zero stuffing: the even taps make the first sample, the odd ones the second. */
	double first = 0, second = 0;
	for(int i = 0; i < SS_DSP_OS_TAPS; i += 2) first += o->taps[i] * o->input[i >> 1];
	for(int i = 1; i < SS_DSP_OS_TAPS; i += 2) second += o->taps[i] * o->input[i >> 1];
	o->first = 2 * first;
	o->second = 2 * second;
}
double ss_dsp_oversampler_down(SS_DSPOversampler *o, double first, double second) {
	memmove(o->doubled + 2, o->doubled, (SS_DSP_OS_TAPS - 2) * sizeof(double));
	o->doubled[1] = first;
	o->doubled[0] = second;
	double y = 0;
	for(int i = 0; i < SS_DSP_OS_TAPS; i++) y += o->taps[i] * o->doubled[i];
	return y;
}
void ss_dsp_oversampler_clear(SS_DSPOversampler *o) {
	memset(o->input, 0, sizeof(o->input));
	memset(o->doubled, 0, sizeof(o->doubled));
}
