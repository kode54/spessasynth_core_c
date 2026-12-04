/*
 * kaiser.c
 * Port of upstream effects/dsp/kaiser.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>

#include "kaiser.h"

double ss_dsp_bessel_i0(double x) {
	double sum = 1, term = 1;
	for(int k = 1; k < 32; k++) {
		term *= (x / (2.0 * k)) * (x / (2.0 * k));
		sum += term;
	}
	return sum;
}
double ss_dsp_kaiser(double t, double beta) {
	return ss_dsp_bessel_i0(beta * sqrt(1 - t * t)) / ss_dsp_bessel_i0(beta);
}
