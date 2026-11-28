/*
 * biquad.c
 * Port of upstream effects/gs/implementation/dsp/blocks/biquad.ts.
 */
#include <math.h>

#include "biquad.h"
#include "first_order_filter.h"

void ss_efx_biquad_init(SS_EFXBiquad *b, double sr) {
	b->b0 = 1; b->b1 = 0; b->b2 = 0; b->a1 = 0; b->a2 = 0;
	b->s1 = 0; b->s2 = 0; b->sr = sr;
}
void ss_efx_biquad_off(SS_EFXBiquad *b) {
	b->b0 = 1; b->b1 = b->b2 = b->a1 = b->a2 = 0;
}
void ss_efx_biquad_analog(SS_EFXBiquad *b, double n2, double n1, double n0,
                          double d2, double d1, double d0) {
	const double a0 = d2 + d1 + d0;
	b->b0 = (n2 + n1 + n0) / a0;
	b->b1 = (2 * (n0 - n2)) / a0;
	b->b2 = (n2 - n1 + n0) / a0;
	b->a1 = (2 * (d0 - d2)) / a0;
	b->a2 = (d2 - d1 + d0) / a0;
}
void ss_efx_biquad_pole_zero(SS_EFXBiquad *b, double pole, double poleQ,
                             double zero, double zeroQ) {
	const double wp = ss_gs_fo_prewarp(pole, b->sr);
	const double wz = ss_gs_fo_prewarp(zero, b->sr);
	ss_efx_biquad_analog(b, 1, wz / zeroQ, wz * wz, 1, wp / poleQ, wp * wp);
}
void ss_efx_biquad_peaking(SS_EFXBiquad *b, double freq, double q, double gainDb) {
	const double g = pow(10.0, gainDb / 20.0);
	/* A cut is the exact inverse of the boost; Q belongs to the boost side. */
	if(g >= 1) ss_efx_biquad_pole_zero(b, freq, q, freq, q / g);
	else ss_efx_biquad_pole_zero(b, freq, g * q, freq, q);
}
double ss_efx_biquad_process(SS_EFXBiquad *b, double x) {
	const double y = b->b0 * x + b->s1;
	double s1 = b->b1 * x - b->a1 * y + b->s2;
	double s2 = b->b2 * x - b->a2 * y;
	if(fabs(s1) < SS_GS_FLUSH) s1 = 0;
	if(fabs(s2) < SS_GS_FLUSH) s2 = 0;
	b->s1 = s1; b->s2 = s2;
	return y;
}
void ss_efx_biquad_clear(SS_EFXBiquad *b) { b->s1 = 0; b->s2 = 0; }
