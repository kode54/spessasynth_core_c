/*
 * wah.c
 * Port of upstream effects/gs/implementation/dsp/blocks/wah.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>

#include "wah.h"
#include "../hardware.h"

#define WAH_ATTACK 1.03662109375
#define WAH_ATTACK_SEED 0.0000002384185791015625 /* 2^-22 */
#define WAH_RELEASE (1.0 - 1.0 / 2048.0)
#define WAH_SMOOTHER (255.0 / 256.0)

static double wah_side_chain_hz(void) {
	return (SS_GS_HARDWARE_RATE / M_PI) * atan((1 - 53.0 / 128) / (1 + 53.0 / 128));
}
static double wah_side_chain_gain(void) {
	return (2.0 * 91) / 128 / (1 + 53.0 / 128);
}

void ss_efx_wah_init(SS_EFXWah *w, double sr) {
	ss_efx_biquad_init(&w->filter, sr);
	ss_gs_lfo_init(&w->lfo, sr);
	ss_gs_fo_init(&w->side1, sr);
	ss_gs_fo_highpass_gain(&w->side1, wah_side_chain_hz(), wah_side_chain_gain());
	ss_gs_fo_init(&w->side2, sr);
	ss_gs_fo_highpass_gain(&w->side2, wah_side_chain_hz(), wah_side_chain_gain());
	w->scale = SS_GS_HARDWARE_RATE / sr;
	w->attack = pow(WAH_ATTACK, w->scale);
	w->attack_seed = (WAH_ATTACK_SEED * (w->attack - 1)) / (WAH_ATTACK - 1);
	w->release = pow(WAH_RELEASE, w->scale);
	w->smoothing = 1 - pow(WAH_SMOOTHER, w->scale);
	w->band_pass = false; w->up = true; w->envelope_on = true;
	w->peak = 0; w->peak_value = 0; w->manual = 0; w->sensitivity = 0; w->depth = 0;
	w->envelope = 0; w->coefficient = 0; w->last_coefficient = -1; w->last_damping = -1;
}
static void wah_update_peak(SS_EFXWah *w) {
	w->peak = w->band_pass ? 4.0 * pow(40.0, -w->peak_value / 127.0)
	                       : pow(25.0, -w->peak_value / 127.0);
	w->last_coefficient = -1;
}
void ss_efx_wah_set_filter_type(SS_EFXWah *w, bool bp) { w->band_pass = bp; wah_update_peak(w); }
void ss_efx_wah_set_peak(SS_EFXWah *w, int value) { w->peak_value = value; wah_update_peak(w); }
void ss_efx_wah_set_manual(SS_EFXWah *w, double m) { w->manual = m; }
void ss_efx_wah_set_sensitivity(SS_EFXWah *w, double s) { w->sensitivity = 4 * s; }
void ss_efx_wah_set_rate(SS_EFXWah *w, double hz) { ss_gs_lfo_set_rate(&w->lfo, hz); }
void ss_efx_wah_set_depth(SS_EFXWah *w, double d) { w->depth = d; }
void ss_efx_wah_set_polarity(SS_EFXWah *w, bool up) { w->up = up; }
void ss_efx_wah_set_envelope(SS_EFXWah *w, bool on) { w->envelope_on = on; }

static void wah_design(SS_EFXWah *w, double f, double s1) {
	w->last_coefficient = f;
	w->last_damping = s1;
	const double sr = w->filter.sr;
	const double fd = f * s1 * (w->band_pass ? 1 : w->peak);
	const double s2 = 4 - 2 * fd - f * f;
	const double w32 = f / sqrt(s2);
	if(w->band_pass) {
		const double width = (2 * fd) / s2;
		double low = sqrt(w32 * w32 + 0.25 * width * width) - 0.5 * width;
		double high = low + width;
		if(w->scale != 1) {
			const double lowHz = (SS_GS_HARDWARE_RATE / M_PI) * atan(low);
			const double highHz = (SS_GS_HARDWARE_RATE / M_PI) * atan(high);
			low = ss_gs_fo_prewarp(lowHz, sr);
			/* Keep the edges' ratio in Hz below the prewarp clamp (a band with no damping). */
			high = fmax(ss_gs_fo_prewarp(highHz, sr), (low * highHz) / lowHz);
		}
		const double band = high - low;
		ss_efx_biquad_analog(&w->filter, 0, (127.0 / 64) * band, 0, 1, band, low * high);
	} else {
		const double l = w->scale == 1 ? 1
			: w32 / ss_gs_fo_prewarp((SS_GS_HARDWARE_RATE / M_PI) * atan(w32), sr);
		const double n = (127.0 / 128) * 0.5 * f * f;
		ss_efx_biquad_analog(&w->filter, 0, n * l, n, s2 * l * l, 2 * fd * l, f * f);
	}
}

double ss_efx_wah_process(SS_EFXWah *w, double x) {
	double y = 0;
	if(w->envelope_on) {
		const double v = fabs(ss_gs_fo_process(&w->side2,
			ss_gs_fo_process(&w->side1, (float)x)) * (127.0 / 32) * w->sensitivity);
		double e = w->envelope;
		e = v >= 0.1 * e ? e * w->attack + w->attack_seed : e * w->release;
		if(e > 1) e = 1;
		w->envelope = e;
		y = e < 0.1 ? 4.9609375 * e : 0.5555419921875 * e + 0.4444580078125;
	}
	const double swing = w->depth * fabs(ss_gs_lfo_process(&w->lfo)) + y;
	double cw = w->up ? w->manual - 0.1 + (127.0 / 128) * swing
	                  : w->manual + 0.1 - swing;
	if(cw < 0) cw = 0; if(cw > 1) cw = 1;
	const double target = M_PI * ((127.0 / 128) * cw < 0.5
		? (3 * cw) / 32 + 1.0 / 64
		: (3 * cw) / 8 - 1.0 / 8);
	w->coefficient += w->smoothing * (target - w->coefficient);
	const double f = w->coefficient;
	double s1 = w->band_pass ? w->peak * fmax(0.1, fmin(0.4, f)) : 1;
	s1 = fmin(s1, fmin(1.95, 2 - f));
	if(f != w->last_coefficient || s1 != w->last_damping)
		wah_design(w, f, s1);
	return ss_efx_biquad_process(&w->filter, x);
}
void ss_efx_wah_clear(SS_EFXWah *w) {
	ss_efx_biquad_clear(&w->filter);
	ss_gs_lfo_clear(&w->lfo);
	ss_gs_fo_clear(&w->side1); ss_gs_fo_clear(&w->side2);
	w->envelope = 0; w->coefficient = 0; w->last_coefficient = -1;
}
