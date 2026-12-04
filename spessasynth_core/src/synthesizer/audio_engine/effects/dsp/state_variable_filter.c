/*
 * state_variable_filter.c
 * Port of upstream effects/dsp/state_variable_filter.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>

#include "state_variable_filter.h"
#include "first_order_filter.h"

/* The pole limit of ChamberlinBandPass below the reference rate: poles under the
 * knee (0.19 of the host rate) keep their frequency, ones above bend smoothly toward
 * 0.49 of it. Fitted at 22.05 kHz to the filter at 44.1 kHz. */
#define POLE_KNEE 0.6
#define POLE_RANGE (0.49 * M_PI - POLE_KNEE)

void ss_dsp_svf_filter_init(SS_DSPStateVariableFilter *f, double sr, double referenceRate) {
	ss_dsp_svf_init(&f->svf, sr);
	f->referenceRate = referenceRate;
}

/* The Chamberlin poles at the reference rate on the analog side, moved to the host
 * rate's prewarped axis. Exists while k^2 + 2k/q < 4 (the hardware's stable range). */
static void svf_prototype(const SS_DSPStateVariableFilter *f, double frequency, double q,
                          double *w, double *resonance, double *s2out) {
	const double k = 2 * sin(M_PI * frequency / f->referenceRate);
	const double dk = k / q;
	const double s2 = 4 - 2 * dk - k * k;
	const double wReference = k / sqrt(s2);
	*w = ss_dsp_svf_prewarp(&f->svf, (f->referenceRate / M_PI) * atan(wReference));
	*resonance = (k * sqrt(s2)) / (2 * dk);
	*s2out = s2;
}
void ss_dsp_svf_filter_highpass(SS_DSPStateVariableFilter *f, double frequency, double q) {
	double w, resonance, s2;
	svf_prototype(f, frequency, q, &w, &resonance, &s2);
	/* The Chamberlin high pass is (1 - z^-1)^2 over its poles: 4 s^2 analog. */
	ss_dsp_svf_analog(&f->svf, 4 / s2, 0, 0, 1, w / resonance, w * w);
}
void ss_dsp_svf_filter_lowpass(SS_DSPStateVariableFilter *f, double frequency, double q) {
	double w, resonance, s2;
	svf_prototype(f, frequency, q, &w, &resonance, &s2);
	/* The Chamberlin low pass is k^2 z^-1 over its poles: unity at DC and a real zero
	 * pair at +-1 on the analog side (a quarter of the reference rate prewarped). */
	const double zero = ss_dsp_svf_prewarp(&f->svf, f->referenceRate / 4.0);
	ss_dsp_svf_analog(&f->svf, -(w * w) / (zero * zero), 0, w * w, 1, w / resonance, w * w);
}

void ss_dsp_chamberlin_init(SS_DSPChamberlinBandPass *b, double sr, double referenceRate) {
	ss_dsp_svf_init(&b->svf, sr);
	b->scale = referenceRate / sr;
}
void ss_dsp_chamberlin_set(SS_DSPChamberlinBandPass *b, double f, double q) {
	/* At the reference rate the poles are s2 s^2 + 2 F q s + F^2, the zeros 2 F s (1 + s). */
	const double s2 = 4 - 2 * f * q - f * f;
	const double root = sqrt(s2);
	double g = f / root;
	if(b->scale != 1) {
		double angle = atan(g) * b->scale;
		if(b->scale > 1 && angle > POLE_KNEE)
			angle = POLE_KNEE + POLE_RANGE * tanh((angle - POLE_KNEE) / POLE_RANGE);
		g = tan(angle);
	}
	const double k = (2 * q) / root;
	const double bandPass = 2 / root;
	const double highPass = (bandPass * g) / b->scale;
	/* The high pass is the input less k times the band pass and the low pass. */
	ss_dsp_svf_mix(&b->svf, g, k, highPass, bandPass - highPass * k, -highPass);
}
