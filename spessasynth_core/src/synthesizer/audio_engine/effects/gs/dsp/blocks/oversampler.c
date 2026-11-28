/*
 * oversampler.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/oversampler.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <string.h>

#include "kaiser.h"
#include "oversampler.h"

void ss_efx_oversampler_init(SS_EFXOversampler *o) {
	const double beta = 8.0;
	for(int i = 0; i < SS_EFX_OS_TAPS; i++) {
		const double t = (i - (SS_EFX_OS_TAPS - 1) / 2.0) / 2.0;
		const double sinc = t == 0 ? 1 : sin(M_PI * t) / (M_PI * t);
		o->taps[i] = 0.5 * sinc * ss_gs_kaiser((i - (SS_EFX_OS_TAPS - 1) / 2.0) /
			((SS_EFX_OS_TAPS - 1) / 2.0), beta);
	}
	ss_efx_oversampler_clear(o);
	o->first = 0; o->second = 0;
}
void ss_efx_oversampler_up(SS_EFXOversampler *o, double x) {
	for(int i = SS_EFX_OS_TAPS - 1; i > 0; i--) o->input[i] = o->input[i - 1];
	o->input[0] = x;
	/* Zero stuffing: the even taps make the first sample, the odd ones the
	 * second (times 2 for the zeros). */
	double first = 0, second = 0;
	for(int i = 0; i < SS_EFX_OS_TAPS; i += 2) first += o->taps[i] * o->input[i >> 1];
	for(int i = 1; i < SS_EFX_OS_TAPS; i += 2) second += o->taps[i] * o->input[i >> 1];
	o->first = 2 * first;
	o->second = 2 * second;
}
double ss_efx_oversampler_down(SS_EFXOversampler *o, double first, double second) {
	for(int i = SS_EFX_OS_TAPS - 1; i >= 2; i--) o->doubled[i] = o->doubled[i - 2];
	o->doubled[1] = first;
	o->doubled[0] = second;
	double y = 0;
	for(int i = 0; i < SS_EFX_OS_TAPS; i++) y += o->taps[i] * o->doubled[i];
	return y;
}
void ss_efx_oversampler_clear(SS_EFXOversampler *o) {
	memset(o->input, 0, sizeof(o->input));
	memset(o->doubled, 0, sizeof(o->doubled));
}
