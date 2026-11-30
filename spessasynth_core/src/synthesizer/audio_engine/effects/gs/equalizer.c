/*
 * equalizer.c
 * The default GS system equalizer (port of upstream
 * effects/gs/implementation/equalizer.ts): two first-order shelving bands in
 * transposed direct form II, low shelf feeding high shelf, per channel.
 */

#if __has_include(<spessasynth_core/gs_equalizer.h>)
#include <spessasynth_core/gs_equalizer.h>
#else
#include "spessasynth/synthesizer/dsp/gs_equalizer.h"
#endif

#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>

/* Corner frequencies measured on the SC-88; the selector is masked to one bit. */
static const double gs_low_frequencies[2] = { 225.0, 425.0 };
static const double gs_high_frequencies[2] = { 3000.0, 6000.0 };

struct SS_GSEqualizer {
	double sample_rate;
	/* Normalized first order coefficients (a0 = 1). */
	double low_b0, low_b1, low_a1;
	double high_b0, high_b1, high_a1;
	/* Transposed direct form II state. */
	double low_z_left, low_z_right, high_z_left, high_z_right;
	double low_frequency, low_gain, high_frequency, high_gain;
};

/* The shelf design for one band: corner below Nyquist, gain 0..127 mapped to
 * -12..+12 dB around 64, and whether the band is a cut (then the zero and pole
 * halves of the transfer function swap). */
static void gs_eq_band(const SS_GSEqualizer *eq, double frequency, double gain,
                       double *k, double *g, bool *cut) {
	const double fc = fmin(frequency, eq->sample_rate * 0.45);
	double db = gain - 64.0;
	if(db < -12.0) db = -12.0;
	if(db > 12.0) db = 12.0;
	*k = tan((M_PI * fc) / eq->sample_rate);
	*g = pow(10.0, fabs(db) / 20.0);
	*cut = db < 0.0;
}

static void gs_eq_update_low(SS_GSEqualizer *eq) {
	double k, g;
	bool cut;
	gs_eq_band(eq, gs_low_frequencies[((int)eq->low_frequency) & 1], eq->low_gain, &k, &g, &cut);
	double b0 = 1.0 + k;
	double b1 = k - 1.0;
	double a0 = 1.0 + k / g;
	double a1 = k / g - 1.0;
	if(cut) {
		const double tb0 = b0, tb1 = b1;
		b0 = a0; b1 = a1; a0 = tb0; a1 = tb1;
	}
	eq->low_b0 = b0 / a0;
	eq->low_b1 = b1 / a0;
	eq->low_a1 = a1 / a0;
}

static void gs_eq_update_high(SS_GSEqualizer *eq) {
	double k, g;
	bool cut;
	gs_eq_band(eq, gs_high_frequencies[((int)eq->high_frequency) & 1], eq->high_gain, &k, &g, &cut);
	double b0 = g * (1.0 + k);
	double b1 = g * (k - 1.0);
	double a0 = 1.0 + g * k;
	double a1 = g * k - 1.0;
	if(cut) {
		const double tb0 = b0, tb1 = b1;
		b0 = a0; b1 = a1; a0 = tb0; a1 = tb1;
	}
	eq->high_b0 = b0 / a0;
	eq->high_b1 = b1 / a0;
	eq->high_a1 = a1 / a0;
}

SS_GSEqualizer *ss_gs_equalizer_create(uint32_t sample_rate) {
	SS_GSEqualizer *eq = calloc(1, sizeof(*eq));
	if(!eq) return NULL;
	eq->sample_rate = (double)sample_rate;
	eq->low_frequency = 0.0;
	eq->low_gain = 64.0;
	eq->high_frequency = 0.0;
	eq->high_gain = 64.0;
	gs_eq_update_low(eq);
	gs_eq_update_high(eq);
	return eq;
}

void ss_gs_equalizer_free(SS_GSEqualizer *equalizer) {
	free(equalizer);
}

void ss_gs_equalizer_reset(SS_GSEqualizer *eq) {
	if(!eq) return;
	eq->low_z_left = eq->low_z_right = 0.0;
	eq->high_z_left = eq->high_z_right = 0.0;
	eq->low_frequency = 0.0;
	eq->low_gain = 64.0;
	eq->high_frequency = 0.0;
	eq->high_gain = 64.0;
	gs_eq_update_low(eq);
	gs_eq_update_high(eq);
}

void ss_gs_equalizer_set_low_frequency(SS_GSEqualizer *eq, int value) {
	if(!eq) return;
	eq->low_frequency = (double)value;
	gs_eq_update_low(eq);
}

void ss_gs_equalizer_set_low_gain(SS_GSEqualizer *eq, int value) {
	if(!eq) return;
	eq->low_gain = (double)value;
	gs_eq_update_low(eq);
}

void ss_gs_equalizer_set_high_frequency(SS_GSEqualizer *eq, int value) {
	if(!eq) return;
	eq->high_frequency = (double)value;
	gs_eq_update_high(eq);
}

void ss_gs_equalizer_set_high_gain(SS_GSEqualizer *eq, int value) {
	if(!eq) return;
	eq->high_gain = (double)value;
	gs_eq_update_high(eq);
}

void ss_gs_equalizer_process(SS_GSEqualizer *eq,
                             const float *input_left, const float *input_right,
                             float *output_left, float *output_right,
                             int start_index, int sample_count) {
	if(!eq || sample_count <= 0) return;

	const double low_b0 = eq->low_b0, low_b1 = eq->low_b1, low_a1 = eq->low_a1;
	const double high_b0 = eq->high_b0, high_b1 = eq->high_b1, high_a1 = eq->high_a1;
	double low_zl = eq->low_z_left, low_zr = eq->low_z_right;
	double high_zl = eq->high_z_left, high_zr = eq->high_z_right;

	for(int i = 0; i < sample_count; i++) {
		const int o = start_index + i;

		/* Left: low shelf into high shelf. */
		double x = input_left[i];
		double y = low_b0 * x + low_zl;
		low_zl = low_b1 * x - low_a1 * y;
		x = y;
		y = high_b0 * x + high_zl;
		high_zl = high_b1 * x - high_a1 * y;
		output_left[o] += (float)y;

		/* Right. */
		x = input_right[i];
		y = low_b0 * x + low_zr;
		low_zr = low_b1 * x - low_a1 * y;
		x = y;
		y = high_b0 * x + high_zr;
		high_zr = high_b1 * x - high_a1 * y;
		output_right[o] += (float)y;
	}

	eq->low_z_left = low_zl;
	eq->low_z_right = low_zr;
	eq->high_z_left = high_zl;
	eq->high_z_right = high_zr;
}
