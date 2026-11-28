/*
 * dynamics.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/dynamics.ts.
 */
#include "dynamics.h"

#include <math.h>
#include <stdlib.h>

#include "../glue.h"
#include "../hardware.h"

double ss_efx_detector_gain(int value) {
	return 4.0 * pow(2.0, (-10.0 * (127.0 - (double)value)) / 127.0);
}

double ss_efx_recovery_rate(int value) {
	return pow(2.0, 7.5583 + (double)value / 27.33) / 2097.15;
}

void ss_efx_dynamics_init(SS_EFXDynamics *d, double sr, double lookaheadSeconds) {
	d->sampleRate = sr;
	d->step = SS_GS_HARDWARE_RATE / sr;
	ss_gs_fo_init(&d->dcBlocker, sr);
	ss_gs_fo_highpass(&d->dcBlocker, SS_GS_DC_BLOCKER_HZ);
	/* Whole samples: interpolating the line would low pass the signal. */
	d->lookaheadSamples = (unsigned)(lookaheadSeconds * sr + 0.5);
	ss_gs_delay_init(&d->lookahead, d->lookaheadSamples);
	/* A one-pole smoother of the gain, 0.672 per 32 kHz sample (78 us). */
	d->smoothing = 1.0 - pow(0.671875, d->step);
	d->detectorGain = 0.0;
	d->postGain = 1.0;
	d->gain = SS_EFX_DYN_INITIAL_GAIN;
	d->envelope = SS_EFX_DYN_INITIAL_GAIN;
}
void ss_efx_dynamics_free(SS_EFXDynamics *d) { ss_gs_delay_free(&d->lookahead); }
void ss_efx_dynamics_set_post_gain(SS_EFXDynamics *d, double gain) { d->postGain = gain; }

void ss_efx_dynamics_clear(SS_EFXDynamics *d) {
	ss_gs_fo_clear(&d->dcBlocker);
	ss_gs_delay_clear(&d->lookahead);
	d->gain = SS_EFX_DYN_INITIAL_GAIN;
	d->envelope = SS_EFX_DYN_INITIAL_GAIN;
}

bool ss_efx_dynamics_detect(SS_EFXDynamics *d, double x) {
	const float h = ss_gs_fo_process(&d->dcBlocker, (float)x);
	ss_gs_delay_write(&d->lookahead, h);
	/* The detector sees the current input under the gain.  It saturates at
	 * full scale before the last x4, so a hot input can close the gain in one
	 * step. */
	const double over = 3.96875 * fmin(d->detectorGain * fabs(d->gain * (double)h), 1.0)
	                  - SS_EFX_DYN_THRESHOLD;
	if(over < 0.0) return false;
	d->gain *= pow(1.0 - fmin(over, 1.0), d->step);
	return true;
}

double ss_efx_dynamics_apply(SS_EFXDynamics *d, double g) {
	d->envelope += d->smoothing * (g - d->envelope);
	return (double)ss_gs_delay_read(&d->lookahead, d->lookaheadSamples) * d->envelope;
}

void ss_efx_compressor_init(SS_EFXCompressor *c, double sr, double lookaheadSeconds) {
	ss_efx_dynamics_init(&c->base, sr, lookaheadSeconds);
	ss_efx_mono_mix_init(&c->average, sr);
	c->makeup = 1.0;
	c->recovery = 0.0;
}
void ss_efx_compressor_free(SS_EFXCompressor *c) {
	ss_efx_mono_mix_free(&c->average);
	ss_efx_dynamics_free(&c->base);
}
void ss_efx_compressor_clear(SS_EFXCompressor *c) {
	ss_efx_dynamics_clear(&c->base);
	ss_efx_mono_mix_clear(&c->average);
}
void ss_efx_compressor_set_makeup(SS_EFXCompressor *c, double gain) {
	/* The detector sees the signal at the output's level, so the output
	 * ceiling stays put and the knee moves down as the gain goes up. */
	c->base.detectorGain = gain;
	c->makeup = gain;
}
void ss_efx_compressor_set_recovery_rate(SS_EFXCompressor *c, double perSecond) {
	c->recovery = perSecond / c->base.sampleRate;
}

double ss_efx_compressor_process(SS_EFXCompressor *c, double x) {
	SS_EFXDynamics *d = &c->base;
	if(!ss_efx_dynamics_detect(d, x)) d->gain = fmin(1.0, d->gain + c->recovery);
	const double compressed = ss_efx_saturate(
		ss_efx_saturate(4.0 * ss_efx_dynamics_apply(d, d->gain)) * c->makeup);
	/* Two samples averaged and x4: 2 (y[n] + y[n-1]) at 32 kHz. */
	const double averaged = ss_efx_saturate(
		4.0 * ss_efx_mono_mix_process(&c->average, compressed, compressed));
	return ss_efx_saturate(averaged * d->postGain);
}

void ss_efx_limiter_init(SS_EFXLimiter *l, double sr, double lookaheadSeconds) {
	ss_efx_dynamics_init(&l->base, sr, lookaheadSeconds);
	l->floor = SS_EFX_LIMITER_FLOOR * l->base.step;
	l->release = 1.0;
	for(int i = 0; i < 3; i++) l->slopes[i] = l->offsets[i] = 0.0;
}
void ss_efx_limiter_free(SS_EFXLimiter *l) { ss_efx_dynamics_free(&l->base); }
void ss_efx_limiter_clear(SS_EFXLimiter *l) { ss_efx_dynamics_clear(&l->base); }
void ss_efx_limiter_set_threshold(SS_EFXLimiter *l, double gain) {
	l->base.detectorGain = gain;
}
void ss_efx_limiter_set_release(SS_EFXLimiter *l, double timeConstant) {
	l->release = exp(1.0 / (timeConstant * l->base.sampleRate));
}

/* The first segment per ratio index: it keeps a floor, so the lower ratios
 * never close fully. */
static const double LIMITER_FIRST_SEGMENT[4][2] = {
	{ 15.26, 0.1624 }, { 7.5402, 0.024 }, { 2.8669, 0.002747 }, { 1.0, 0.0 }
};
static const double LIMITER_EXPONENTS[4] = { 0.25, 0.5, 0.75, 1.0 };

void ss_efx_limiter_set_ratio(SS_EFXLimiter *l, int ratio) {
	const double e = LIMITER_EXPONENTS[ratio];
	l->slopes[0] = LIMITER_FIRST_SEGMENT[ratio][0];
	l->offsets[0] = LIMITER_FIRST_SEGMENT[ratio][1];
	l->slopes[1] = (pow(0.1, e) - pow(0.01, e)) / 0.09;
	l->offsets[1] = pow(0.01, e) - l->slopes[1] * 0.01;
	l->slopes[2] = (1.0 - pow(0.1, e)) / 0.9;
	l->offsets[2] = pow(0.1, e) - l->slopes[2] * 0.1;
}

double ss_efx_limiter_process(SS_EFXLimiter *l, double x) {
	SS_EFXDynamics *d = &l->base;
	if(!ss_efx_dynamics_detect(d, x))
		d->gain = fmin(1.0, d->gain * l->release + l->floor);
	const double g = d->gain;
	const int s = g < 0.01 ? 0 : (g < 0.1 ? 1 : 2);
	return ss_efx_saturate(
		ss_efx_dynamics_apply(d, l->slopes[s] * g + l->offsets[s]) * d->postGain);
}
