/*
 * kaiser.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/kaiser.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>

#include "kaiser.h"

double ss_gs_bessel_i0(double x) {
	double sum = 1, term = 1;
	for(int k = 1; k < 32; k++) {
		term *= (x / (2.0 * k)) * (x / (2.0 * k));
		sum += term;
	}
	return sum;
}
double ss_gs_kaiser(double t, double beta) {
	return ss_gs_bessel_i0(beta * sqrt(1 - t * t)) / ss_gs_bessel_i0(beta);
}
