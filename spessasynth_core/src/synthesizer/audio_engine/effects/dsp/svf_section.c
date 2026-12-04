/*
 * svf_section.c
 * Port of upstream effects/dsp/svf_section.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>

#include "svf_section.h"
#include "first_order_filter.h"

void ss_dsp_svf_init(SS_DSPSVF *s, double sr) {
	s->sr = sr;
	s->a1 = 1; s->a2 = 0; s->a3 = 0;
	s->m0 = 1; s->m1 = 0; s->m2 = 0;
	s->s1 = 0; s->s2 = 0;
	s->k = 0;
}
void ss_dsp_svf_off(SS_DSPSVF *s) {
	/* The integrators keep running on the last poles, so a band that comes back
	 * on starts from its input. */
	s->m0 = 1; s->m1 = 0; s->m2 = 0;
}
void ss_dsp_svf_mix(SS_DSPSVF *s, double g, double k, double m0, double m1, double m2) {
	const double a1 = 1 / (1 + g * (g + k));
	s->a1 = a1;
	s->a2 = g * a1;
	s->a3 = g * g * a1;
	s->m0 = m0; s->m1 = m1; s->m2 = m2;
}
void ss_dsp_svf_analog(SS_DSPSVF *s, double n2, double n1, double n0,
                       double d2, double d1, double d0) {
	const double g = sqrt(d0 / d2);
	const double k = d1 / (d2 * g);
	const double m0 = n2 / d2;
	const double m2 = n0 / d0 - m0;
	/* The damped band pass carries on where it was; states are 0 before the first
	 * design. Band passes, peaking bands and notches have m2 exactly 0. */
	if(k > s->k || m2 == 0) s->s1 *= s->k / k;
	s->k = k;
	ss_dsp_svf_mix(s, g, k, m0, n1 / (d2 * g) - m0 * k, m2);
}
void ss_dsp_svf_follow(SS_DSPSVF *s, const SS_DSPSVF *other) {
	s->a1 = other->a1; s->a2 = other->a2; s->a3 = other->a3;
	s->m0 = other->m0; s->m1 = other->m1; s->m2 = other->m2;
}
double ss_dsp_svf_process(SS_DSPSVF *s, double x) {
	const double s1 = s->s1, s2 = s->s2;
	const double v3 = x - s2;
	const double v1 = s->a1 * s1 + s->a2 * v3;
	const double v2 = s2 + s->a2 * s1 + s->a3 * v3;
	const double next1 = 2 * v1 - s1;
	const double next2 = 2 * v2 - s2;
	s->s1 = fabs(next1) < SS_DSP_FLUSH ? 0 : next1;
	s->s2 = fabs(next2) < SS_DSP_FLUSH ? 0 : next2;
	return s->m0 * x + s->m1 * v1 + s->m2 * v2;
}
void ss_dsp_svf_clear(SS_DSPSVF *s) { s->s1 = 0; s->s2 = 0; }

void ss_dsp_svf_peaking(SS_DSPSVF *s, double frequency, double q, double gainDb) {
	const double g = pow(10.0, gainDb / 20.0);
	if(g >= 1) ss_dsp_svf_pole_zero(s, frequency, q, frequency, q / g);
	else ss_dsp_svf_pole_zero(s, frequency, g * q, frequency, q);
}
void ss_dsp_svf_pole_zero(SS_DSPSVF *s, double pole, double poleQ, double zero, double zeroQ) {
	const double wp = ss_dsp_svf_prewarp(s, pole);
	const double wz = (zero == pole) ? wp : ss_dsp_svf_prewarp(s, zero);
	ss_dsp_svf_analog(s, 1, wz / zeroQ, wz * wz, 1, wp / poleQ, wp * wp);
}
double ss_dsp_svf_prewarp(const SS_DSPSVF *s, double frequency) {
	return ss_dsp_prewarp(frequency, s->sr);
}
