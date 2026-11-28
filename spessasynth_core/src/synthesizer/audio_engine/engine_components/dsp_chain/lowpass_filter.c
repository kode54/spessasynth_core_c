/**
 * lowpass_filter.c
 * SoundFont2 biquad lowpass filter.  Direct port of lowpass_filter.ts.
 *
 * Original coefficient calculation ported from meltysynth by sinshu.
 */

#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>
#include <string.h>
#if __has_include(<spessasynth_core/spessasynth.h>)
#include <spessasynth_core/synth.h>
#else
#include "spessasynth/synthesizer/synth.h"
#endif

#define FILTER_SMOOTHING_FACTOR 0.03

extern double ss_abs_cents_to_hz(int cents);
extern double ss_centibel_attenuation_to_gain(double cb);

/* ── Cached coefficient table ───────────────────────────────────────────────
 * Indexed as cache[resonance_cb][cutoff_cents_floor].
 * resonance_cb: 0..960 (limited by SS_GEN_INITIAL_FILTER_Q max)
 * cutoff_cents: 1500..13500
 * We pre-allocate a flat array sized [961][12001].
 */
#define CACHE_RES_MAX 961
#define CACHE_CENTS_MIN 1500
#define CACHE_CENTS_MAX 13500
#define CACHE_CENTS_SIZE (CACHE_CENTS_MAX - CACHE_CENTS_MIN + 1) /* 12001 */

typedef struct {
	double a0, a1, a2, a3, a4;
	bool valid;
} CachedCoeff;

/* Lazily allocated.  NULL = not yet allocated. */
static CachedCoeff *coeff_cache = NULL;
static SS_Mutex *coeff_mutex = NULL;

/* These won't be freed until process termination */
void ss_lowpass_ensure_cache(void) {
	if(coeff_cache) return;
	size_t total = (size_t)CACHE_RES_MAX * (size_t)CACHE_CENTS_SIZE;
	coeff_cache = (CachedCoeff *)calloc(total, sizeof(CachedCoeff));
	coeff_mutex = ss_mutex_create();
}

static CachedCoeff *get_cached(int resonance_cb, int cutoff_cents) {
	if(!coeff_cache) return NULL;
	if(resonance_cb < 0 || resonance_cb >= CACHE_RES_MAX) return NULL;
	if(cutoff_cents < CACHE_CENTS_MIN || cutoff_cents > CACHE_CENTS_MAX) return NULL;
	int ci = cutoff_cents - CACHE_CENTS_MIN;
	return &coeff_cache[(size_t)resonance_cb * CACHE_CENTS_SIZE + ci];
}

/* ── Coefficient calculation ─────────────────────────────────────────────── */

static void calculate_coefficients(SS_LowpassFilter *f, double cutoff_cents) {
	int ci = (int)cutoff_cents; /* floor */
	ss_lowpass_ensure_cache();
	/* Only the lowpass (type 0) is cached; the SFe types compute directly. */
	CachedCoeff *cached = NULL;
	if(f->type == 0) {
		ss_mutex_enter(coeff_mutex);
		cached = get_cached(f->resonance_cb, ci);
		if(cached && cached->valid) {
			f->a0 = cached->a0;
			f->a1 = cached->a1;
			f->a2 = cached->a2;
			f->a3 = cached->a3;
			f->a4 = cached->a4;
			ss_mutex_leave(coeff_mutex);
			return;
		}
		ss_mutex_leave(coeff_mutex);
	}

	double cutoff_hz = ss_abs_cents_to_hz(ci);
	if(cutoff_hz > f->max_cutoff) cutoff_hz = f->max_cutoff;

	/* Turn resonance to Q: -30.1 cB (3.01 dB) so zero resonance gives
	 * Q = 0.707, a Butterworth response with no peak. The gain reduction of
	 * half the resonance is NOT in the coefficients -- it comes from
	 * initialFilterQ alone and the voice applies it (SFe 4.0 §7.1.1), so the
	 * response here is unscaled and filterQOffset changes Q without level. */
	const double q_cb = f->resonance_cb;
	const double resonance_gain = ss_centibel_attenuation_to_gain(-(q_cb - 30.1));

	const double w = (2.0 * M_PI * cutoff_hz) / (double)f->sample_rate;
	const double cosw = cos(w);
	const double alpha = sin(w) / (2.0 * resonance_gain);

	double b0, b1, b2;
	switch(f->type) {
		case 1: /* highpass */
			b0 = (1.0 + cosw) / 2.0; b1 = -(1.0 + cosw); b2 = b0; break;
		case 2: /* bandpass, constant skirt gain */
			b0 = sin(w) / 2.0; b1 = 0.0; b2 = -b0; break;
		case 3: /* peak */
			b0 = -cosw; b1 = 2.0; b2 = b0; break;
		case 4: /* notch */
			b0 = 1.0; b1 = -2.0 * cosw; b2 = 1.0; break;
		default: /* SF2 lowpass */
			b1 = 1.0 - cosw; b0 = b1 / 2.0; b2 = b0; break;
	}
	const double a0 = 1.0 + alpha;
	const double a1 = -2.0 * cosw;
	const double a2 = 1.0 - alpha;

	f->a0 = b0 / a0;
	f->a1 = b1 / a0;
	f->a2 = b2 / a0;
	f->a3 = a1 / a0;
	f->a4 = a2 / a0;

	if(cached) {
		ss_mutex_enter(coeff_mutex);
		cached->a0 = f->a0;
		cached->a1 = f->a1;
		cached->a2 = f->a2;
		cached->a3 = f->a3;
		cached->a4 = f->a4;
		cached->valid = true;
		ss_mutex_leave(coeff_mutex);
	}
}

/* ── Public API ──────────────────────────────────────────────────────────── */

void ss_lowpass_filter_init(SS_LowpassFilter *f, uint32_t sample_rate) {
	memset(f, 0, sizeof(*f));
	f->sample_rate = sample_rate;
	f->type = 0;
	f->current_initial_fc = 13500.0;
	f->last_target_cutoff = 1e38; /* effectively Infinity */
	f->max_cutoff = (double)sample_rate * 0.45;
	/* Step limit: large jumps take about as long as before, small changes
	 * apply right away (upstream replaced exponential smoothing 08-11-2026). */
	f->smoothing_step = 300.0 * (44100.0 / (double)sample_rate);
	f->initialized = false;
}

/* Pre-warm the coefficient cache for q=0, fc=1500..13500 (most common). */
void ss_lowpass_filter_prewarm(uint32_t sample_rate) {
	SS_LowpassFilter dummy;
	ss_lowpass_filter_init(&dummy, sample_rate);
	dummy.resonance_cb = 0;
	for(int i = CACHE_CENTS_MIN; i <= CACHE_CENTS_MAX; i++) {
		calculate_coefficients(&dummy, (float)i);
	}
}

void ss_lowpass_filter_apply(SS_LowpassFilter *f,
                             const int16_t *mod_gens,
                             float *buffer, double *accum, int count,
                             double fc_excursion, double smoothing,
                             double gain, double gain_inc) {
	(void)smoothing; /* replaced by the step limit below */
	int initial_fc = mod_gens[SS_GEN_INITIAL_FILTER_FC];

	if(f->initialized) {
		/* Only the initialFc part is smoothed; the modulation envelope and
		 * LFO excursions are not. Step limit: clamp the per-block change. */
		const double step = f->smoothing_step;
		double delta = (double)initial_fc - f->current_initial_fc;
		if(delta > step) delta = step;
		if(delta < -step) delta = -step;
		f->current_initial_fc += delta;
	} else {
		/* Filter initialization, set the current fc to target */
		f->initialized = true;
		f->current_initial_fc = (double)initial_fc;
	}

	/* The final cutoff for this calculation. Cutoff ceiling (SFe): 13500
	 * means no ceiling. */
	double target_cutoff = f->current_initial_fc + fc_excursion;
	const int max_fc = mod_gens[SS_GEN_MAX_FILTER_FC];
	if(max_fc < 13500 && target_cutoff > (double)max_fc) target_cutoff = (double)max_fc;
	/* SF2 resonance plus the SFe offset; filterQOffset changes Q but not the
	 * level (SFe 4.0 §7.1.1). */
	const int mod_resonance = mod_gens[SS_GEN_INITIAL_FILTER_Q] + mod_gens[SS_GEN_FILTER_Q_OFFSET];
	const int filter_type = mod_gens[SS_GEN_FILTER_TYPE];

	/* Only the lowpass is neutral when open; the other types always run. */
	if(filter_type == 0 && mod_resonance == 0 &&
	   target_cutoff > 13499.0 && f->current_initial_fc > 13499.0) {
		f->current_initial_fc = 13500.0;
		/* Filter is open, apply gain */
		for(int i = 0; i < count; i++) {
			const double gated = (double)buffer[i] * gain;
			if(accum)
				accum[i] += gated;
			else
				buffer[i] = (float)gated;
			gain += gain_inc;
		}
		return;
	}

	/* Check if the frequency, resonance or type changed; recalculate. */
	if(fabs(f->last_target_cutoff - target_cutoff) > 1.0 ||
	   f->resonance_cb != mod_resonance || f->type != filter_type) {
		f->last_target_cutoff = target_cutoff;
		f->resonance_cb = mod_resonance;
		f->type = filter_type;
		calculate_coefficients(f, target_cutoff);
	}

	/* Apply biquad IIR filter */
	double x1 = f->x1, x2 = f->x2;
	double y1 = f->y1, y2 = f->y2;
	const double a0 = f->a0, a1 = f->a1, a2 = f->a2, a3 = f->a3, a4 = f->a4;

	for(int i = 0; i < count; i++) {
		const double input = (double)buffer[i];
		const double filtered = a0 * input + a1 * x1 + a2 * x2 - a3 * y1 - a4 * y2;
		x2 = x1;
		x1 = input;
		y2 = y1;
		y1 = filtered;

		/* Apply filter and THEN gain */
		/* Per SF2 spec apply order, also see */
		/* https://github.com/FluidSynth/fluidsynth/issues/1427 */
		const double gated = filtered * gain;
		if(accum)
			accum[i] += gated;
		else
			buffer[i] = (float)gated;
		gain += gain_inc;
	}

	f->x1 = x1;
	f->x2 = x2;
	f->y1 = y1;
	f->y2 = y2;
}
