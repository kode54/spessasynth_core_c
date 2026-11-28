/*
 * dynamics.h
 * The detector behind the Compressor and the Limiter: one detector on the
 * input under the current gain, a lookahead line, and a gain that falls by
 * the overshoot per sample and recovers below the threshold.  The laws were
 * measured per 32 kHz sample and are mapped to the host rate by time.  Port
 * of upstream effects/gs/implementation/dsp/blocks/dynamics.ts.
 */
#ifndef SS_GS_BLOCKS_DYNAMICS_H
#define SS_GS_BLOCKS_DYNAMICS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "delay_line.h"
#include "first_order_filter.h"
#include "mono_mix.h"

/* The detector level above which the gain comes down, the same for both modes. */
#define SS_EFX_DYN_THRESHOLD (519.0 / 65536.0)
/* The gain a program starts from on a type select (about -100 dB), so a fresh
 * compressor or limiter fades in; the SC-88Pro does that too. */
#define SS_EFX_DYN_INITIAL_GAIN 1e-5
/* The limiter's gain floor recovery per 32 kHz sample.  It is what opens the
 * gain from closed, so it sets how long the fade-in after a type select takes. */
#define SS_EFX_LIMITER_FLOOR 1.34e-7

typedef struct {
	double sampleRate;
	/* The 32 kHz samples per host sample. */
	double step;
	double detectorGain, postGain, gain;
	SS_GSFirstOrder dcBlocker;
	SS_GSDelay lookahead;
	unsigned lookaheadSamples;
	double smoothing;
	double envelope;
} SS_EFXDynamics;

/* The detector gain of a threshold parameter: 1/256 to 4, 0.474 dB per step. */
double ss_efx_detector_gain(int value);
/* The compressor's recovery per second of a sustain parameter (0.09 to 2.25). */
double ss_efx_recovery_rate(int value);

void ss_efx_dynamics_init(SS_EFXDynamics *d, double sr, double lookaheadSeconds);
void ss_efx_dynamics_free(SS_EFXDynamics *d);
void ss_efx_dynamics_set_post_gain(SS_EFXDynamics *d, double gain);
void ss_efx_dynamics_clear(SS_EFXDynamics *d);
/** Writes the input into the lookahead and runs the detector on it.
 *  @return whether the input was over the threshold (the gain came down). */
bool ss_efx_dynamics_detect(SS_EFXDynamics *d, double x);
/** @return the lookahead's output under the smoothed gain. */
double ss_efx_dynamics_apply(SS_EFXDynamics *d, double g);

/* The compressor: the gain recovers linearly, the output has a makeup gain
 * (the "Attack" parameter: the output ceiling stays, the knee moves) and a
 * two-sample average. */
typedef struct {
	SS_EFXDynamics base;
	/* The output average, the same skewed two-sample mean as the mono input. */
	SS_EFXMonoMix average;
	double makeup, recovery;
} SS_EFXCompressor;

void ss_efx_compressor_init(SS_EFXCompressor *c, double sr, double lookaheadSeconds);
void ss_efx_compressor_free(SS_EFXCompressor *c);
void ss_efx_compressor_clear(SS_EFXCompressor *c);
/** The makeup gain below the knee, 1/256 to 4 (the output has 16x of it). */
void ss_efx_compressor_set_makeup(SS_EFXCompressor *c, double gain);
/** How fast the gain comes back, linear in amplitude: the rise per second. */
void ss_efx_compressor_set_recovery_rate(SS_EFXCompressor *c, double perSecond);
double ss_efx_compressor_process(SS_EFXCompressor *c, double x);

/* The limiter: the gain recovers exponentially and goes through the ratio
 * curve. */
typedef struct {
	SS_EFXDynamics base;
	double floor;
	/* The gain curves: three lines g = slope t + offset, split at t = 0.01 and
	 * 0.1.  The upper two are the chords of t^e (e = 1 - 1/ratio), the first
	 * keeps a floor, so the lower ratios never close fully. */
	double slopes[3], offsets[3];
	double release;
} SS_EFXLimiter;

void ss_efx_limiter_init(SS_EFXLimiter *l, double sr, double lookaheadSeconds);
void ss_efx_limiter_free(SS_EFXLimiter *l);
void ss_efx_limiter_clear(SS_EFXLimiter *l);
/** The threshold as the detector gain (1/256 to 4, higher is a lower threshold). */
void ss_efx_limiter_set_threshold(SS_EFXLimiter *l, double gain);
/** How fast the gain comes back, exponentially: the time to grow by e, in seconds. */
void ss_efx_limiter_set_release(SS_EFXLimiter *l, double timeConstant);
/** The ratio index (0-3: 1.5:1 (really 4:3), 2:1, 4:1, 100:1). */
void ss_efx_limiter_set_ratio(SS_EFXLimiter *l, int ratio);
double ss_efx_limiter_process(SS_EFXLimiter *l, double x);

#endif /* SS_GS_BLOCKS_DYNAMICS_H */
