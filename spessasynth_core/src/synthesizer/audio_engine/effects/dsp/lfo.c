/*
 * lfo.c
 * Port of upstream effects/dsp/lfo.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>

#include "lfo.h"

void ss_dsp_lfo_init(SS_DSPLfo *l, double sr) { l->phase = 0; l->increment = 0; l->sr = sr; }
void ss_dsp_lfo_set_rate(SS_DSPLfo *l, double hz) { l->increment = (2 * hz) / l->sr; }
double ss_dsp_lfo_process(SS_DSPLfo *l) {
	double phase = l->phase + l->increment;
	if(phase >= 1) phase -= 2;
	l->phase = phase;
	return phase;
}
void ss_dsp_lfo_clear(SS_DSPLfo *l) { l->phase = 0; }

double ss_dsp_parabolic_sine(double phase) { return 4 * phase * (1 - fabs(phase)); }
double ss_dsp_wrap_phase(double phase) {
	return phase >= 1 ? phase - 2 : (phase < -1 ? phase + 2 : phase);
}
double ss_dsp_raised_cosine(double phase) {
	const double a = fabs(phase);
	/* Past a quarter cycle the cosine is minus the one of the rest of the half cycle. */
	const double u = M_PI * (a > 0.5 ? 1 - a : a);
	const double x = u * u;
	const double c = 1 + x * (-1.0 / 2 + x * (1.0 / 24 + x * (-1.0 / 720 +
		x * (1.0 / 40320 + x * (-1.0 / 3628800 + x / 479001600)))));
	return a > 0.5 ? 0.5 + 0.5 * c : 0.5 - 0.5 * c;
}
double ss_dsp_bent_triangle(double phase) {
	const double t = 2 * fabs(phase) - 1;
	return 0.5 + 0.25 * t * (3 - t * t);
}
