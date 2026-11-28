/*
 * first_order_filter.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/first_order_filter.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>

#include "first_order_filter.h"
#include "../hardware.h"

void ss_gs_fo_init(SS_GSFirstOrder *f, double sr) {
	f->b0 = 1; f->b1 = 0; f->a1 = 0; f->x1 = 0; f->y1 = 0; f->sr = sr;
}
void ss_gs_fo_set(SS_GSFirstOrder *f, double b0, double b1, double a1) {
	f->b0 = b0; f->b1 = b1; f->a1 = a1;
}
void ss_gs_fo_off(SS_GSFirstOrder *f) { ss_gs_fo_set(f, 1, 0, 0); }
double ss_gs_fo_prewarp(double freq, double sr) {
	return tan(M_PI * fmin(freq, sr * 0.49) / sr);
}
void ss_gs_fo_highpass(SS_GSFirstOrder *f, double freq) {
	ss_gs_fo_highpass_gain(f, freq, 1.0);
}
void ss_gs_fo_highpass_gain(SS_GSFirstOrder *f, double freq, double gain) {
	const double t = ss_gs_fo_prewarp(freq, f->sr);
	const double b = gain / (1 + t);
	ss_gs_fo_set(f, b, -b, (1 - t) / (1 + t));
}
void ss_gs_fo_lowpass(SS_GSFirstOrder *f, double freq, double gain) {
	const double t = ss_gs_fo_prewarp(freq, f->sr);
	const double b = (gain * t) / (1 + t);
	ss_gs_fo_set(f, b, b, (1 - t) / (1 + t));
}
void ss_gs_fo_tone(SS_GSFirstOrder *f, bool high_pass, double frequency, double gain) {
	/* The hardware's byte coefficients: the corner it really lands on, and the
	 * zero that the rounded coefficient implies. */
	const double k = tan(M_PI * frequency / SS_GS_HARDWARE_RATE);
	const double c = (1 - k) / (1 + k);
	const double pole = round(128 * c);
	const double corner = (atan((128 - pole) / (128 + pole)) * SS_GS_HARDWARE_RATE) / M_PI;
	if(high_pass)
		ss_gs_fo_highpass_gain(f, corner, (gain * 2 * round(64 * (1 + c))) / (128 + pole));
	else
		ss_gs_fo_lowpass(f, corner, (gain * 2 * round(64 * (1 - c))) / (128 - pole));
}
void ss_gs_fo_gain(SS_GSFirstOrder *f, double gain) { ss_gs_fo_set(f, gain, 0, 0); }
void ss_gs_fo_damp(SS_GSFirstOrder *f, double frequency) {
	const double k = 2 - cos((2 * M_PI * frequency) / SS_GS_HARDWARE_RATE);
	ss_gs_fo_damp_pole(f, k - sqrt(k * k - 1));
}
void ss_gs_fo_damp_pole(SS_GSFirstOrder *f, double pole) {
	const double scale = SS_GS_HARDWARE_RATE / f->sr;
	const double gain = (1 - pole) / (1 + pole);
	const double k = gain, zero = scale, p = gain * scale;
	ss_gs_fo_set(f, (k * (1 + zero)) / (1 + p), (k * (zero - 1)) / (1 + p), (1 - p) / (1 + p));
}
void ss_gs_fo_analog(SS_GSFirstOrder *f, double gain, double scale, double product) {
	ss_gs_fo_set(f, (gain * (1 + scale)) / (1 + product),
		(gain * (scale - 1)) / (1 + product), (1 - product) / (1 + product));
}
void ss_gs_fo_pole_zero(SS_GSFirstOrder *f, double zeroHz, double poleHz, double k) {
	ss_gs_fo_analog(f, k, ss_gs_fo_prewarp(zeroHz, f->sr), ss_gs_fo_prewarp(poleHz, f->sr));
}
void ss_gs_fo_low_shelf(SS_GSFirstOrder *f, double freq, double gainDb) {
	const double w = ss_gs_fo_prewarp(freq, f->sr);
	const double g = pow(10.0, gainDb / 20.0);
	if(g >= 1) ss_gs_fo_analog(f, 1, w, w / g);
	else ss_gs_fo_analog(f, 1, w * g, w);
}
void ss_gs_fo_high_shelf(SS_GSFirstOrder *f, double freq, double gainDb) {
	const double w = ss_gs_fo_prewarp(freq, f->sr);
	const double g = pow(10.0, gainDb / 20.0);
	if(g >= 1) ss_gs_fo_analog(f, g, w, w * g);
	else ss_gs_fo_analog(f, g, w / g, w);
}
float ss_gs_fo_process(SS_GSFirstOrder *f, float x) {
	double y = f->b0 * x + f->b1 * f->x1 + f->a1 * f->y1;
	if(fabs(y) < SS_GS_FLUSH) y = 0;
	f->x1 = x; f->y1 = y;
	return (float)y;
}
void ss_gs_fo_clear(SS_GSFirstOrder *f) { f->x1 = 0; f->y1 = 0; }
