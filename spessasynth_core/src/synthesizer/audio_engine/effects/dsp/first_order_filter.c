/*
 * first_order_filter.c
 * Port of upstream effects/dsp/first_order_filter.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>

#include "first_order_filter.h"

void ss_dsp_fo_init(SS_DSPFirstOrder *f, double sr) {
	f->b0 = 1; f->b1 = 0; f->a1 = 0; f->x1 = 0; f->y1 = 0; f->sr = sr;
}
void ss_dsp_fo_set(SS_DSPFirstOrder *f, double b0, double b1, double a1) {
	f->b0 = b0; f->b1 = b1; f->a1 = a1;
}
void ss_dsp_fo_off(SS_DSPFirstOrder *f) { ss_dsp_fo_set(f, 1, 0, 0); }

double ss_dsp_prewarp(double frequency, double sampleRate) {
	return tan(M_PI * fmin(frequency, sampleRate * 0.49) / sampleRate);
}
double ss_dsp_prototype_corner(double frequency, double sampleRate, double referenceRate) {
	const double prototype = tan(M_PI * frequency / referenceRate) * (referenceRate / sampleRate);
	return atan(prototype) * sampleRate / M_PI;
}
double ss_dsp_allpass_coefficient(double oneMinusA, double scale) {
	const double t = (oneMinusA / (2 - oneMinusA)) * scale;
	return (1 - t) / (1 + t);
}

void ss_dsp_fo_lowpass(SS_DSPFirstOrder *f, double frequency, double gain) {
	const double t = ss_dsp_prewarp(frequency, f->sr);
	const double b = (gain * t) / (1 + t);
	ss_dsp_fo_set(f, b, b, (1 - t) / (1 + t));
}
void ss_dsp_fo_highpass(SS_DSPFirstOrder *f, double frequency, double gain) {
	const double t = ss_dsp_prewarp(frequency, f->sr);
	const double b = gain / (1 + t);
	ss_dsp_fo_set(f, b, -b, (1 - t) / (1 + t));
}
void ss_dsp_fo_damp(SS_DSPFirstOrder *f, double frequency, double referenceRate) {
	const double k = 2 - cos((2 * M_PI * frequency) / referenceRate);
	ss_dsp_fo_damp_pole(f, k - sqrt(k * k - 1), referenceRate);
}
void ss_dsp_fo_damp_pole(SS_DSPFirstOrder *f, double pole, double referenceRate) {
	const double scale = referenceRate / f->sr;
	const double gain = (1 - pole) / (1 + pole);
	ss_dsp_fo_analog(f, gain, scale, gain * scale);
}
void ss_dsp_fo_gain(SS_DSPFirstOrder *f, double gain) { ss_dsp_fo_set(f, gain, 0, 0); }

void ss_dsp_fo_low_shelf(SS_DSPFirstOrder *f, double frequency, double gainDb) {
	const double w = ss_dsp_prewarp(frequency, f->sr);
	const double g = pow(10.0, gainDb / 20.0);
	if(g >= 1) ss_dsp_fo_analog(f, 1, w, w / g);
	else ss_dsp_fo_analog(f, 1, w * g, w);
}
void ss_dsp_fo_high_shelf(SS_DSPFirstOrder *f, double frequency, double gainDb) {
	const double w = ss_dsp_prewarp(frequency, f->sr);
	const double g = pow(10.0, gainDb / 20.0);
	if(g >= 1) ss_dsp_fo_analog(f, g, w, w * g);
	else ss_dsp_fo_analog(f, g, w / g, w);
}
void ss_dsp_fo_low_shelf_plateau(SS_DSPFirstOrder *f, double frequency, double gainDb) {
	const double w = ss_dsp_prewarp(frequency, f->sr);
	const double g = pow(10.0, gainDb / 20.0);
	if(g >= 1) ss_dsp_fo_analog(f, 1, w * g, w);
	else ss_dsp_fo_analog(f, 1, w, w / g);
}
void ss_dsp_fo_high_shelf_plateau(SS_DSPFirstOrder *f, double frequency, double gainDb) {
	const double w = ss_dsp_prewarp(frequency, f->sr);
	const double g = pow(10.0, gainDb / 20.0);
	if(g >= 1) ss_dsp_fo_analog(f, g, w / g, w);
	else ss_dsp_fo_analog(f, g, w, w * g);
}
void ss_dsp_fo_pole_zero(SS_DSPFirstOrder *f, double zeroHz, double poleHz, double k) {
	ss_dsp_fo_analog(f, k, ss_dsp_prewarp(zeroHz, f->sr), ss_dsp_prewarp(poleHz, f->sr));
}
void ss_dsp_fo_analog(SS_DSPFirstOrder *f, double k, double zero, double pole) {
	ss_dsp_fo_set(f, (k * (1 + zero)) / (1 + pole),
		(k * (zero - 1)) / (1 + pole), (1 - pole) / (1 + pole));
}
double ss_dsp_fo_process(SS_DSPFirstOrder *f, double x) {
	double y = f->b0 * x + f->b1 * f->x1 + f->a1 * f->y1;
	if(fabs(y) < SS_DSP_FLUSH) y = 0;
	f->x1 = x; f->y1 = y;
	return y;
}
void ss_dsp_fo_clear(SS_DSPFirstOrder *f) { f->x1 = 0; f->y1 = 0; }
