/**
 * unit_converter.c
 * Converts SoundFont units to audio values using lookup tables.
 * Direct port of unit_converter.ts.
 */

#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>
#if __has_include(<spessasynth_core/spessasynth.h>)
#include <spessasynth_core/synth.h>
#else
#include "spessasynth/synthesizer/synth.h"
#endif

/* ── Timecent lookup table ─────────────────────────────────────────────────
 *   timecentsToSeconds(tc) = 2^(tc/1200)
 *   Range: -15000 to 15000
 */
#define TIMECENT_MIN (-15000)
#define TIMECENT_MAX 15000
#define TIMECENT_SIZE (TIMECENT_MAX - TIMECENT_MIN + 1)

static float timecent_table[TIMECENT_SIZE];
static bool timecent_initialized = false;

static void init_timecent_table(void) {
	if(timecent_initialized) return;
	for(int i = 0; i < TIMECENT_SIZE; i++) {
		int tc = TIMECENT_MIN + i;
		timecent_table[i] = (float)pow(2.0, tc / 1200.0);
	}
	timecent_initialized = true;
}

/* Unclamped conversion (upstream rawTimecentsToSeconds): only values at or
 * below -32768 are instant; values outside the table fall back to pow. */
double ss_raw_timecents_to_seconds(int timecents) {
	if(!timecent_initialized) init_timecent_table();
	if(timecents <= -32768) return 0.0;
	if(timecents < TIMECENT_MIN || timecents > TIMECENT_MAX)
		return pow(2.0, (double)timecents / 1200.0);
	return (double)timecent_table[timecents - TIMECENT_MIN];
}

/* SFe 4.0 section 7.1: -32768 (or below, from a sum) is instant; anything
 * above clamps to at least -12000, which is 1 ms. */
double ss_timecents_to_seconds(int timecents) {
	if(timecents <= -32768) return 0.0;
	if(timecents < -12000) timecents = -12000;
	return ss_raw_timecents_to_seconds(timecents);
}

/* ── Absolute cents -> Hz lookup table ────────────────────────────────────
 *   absCentsToHz(c) = 440 * 2^((c - 6900) / 1200)
 *   Range: -20000 to 16500
 */
#define ABSCENT_MIN (-20000)
#define ABSCENT_MAX 16500
#define ABSCENT_SIZE (ABSCENT_MAX - ABSCENT_MIN + 1)

static float abscent_table[ABSCENT_SIZE];
static bool abscent_initialized = false;

static void init_abscent_table(void) {
	if(abscent_initialized) return;
	for(int i = 0; i < ABSCENT_SIZE; i++) {
		int c = ABSCENT_MIN + i;
		abscent_table[i] = (float)(440.0 * pow(2.0, (c - 6900) / 1200.0));
	}
	abscent_initialized = true;
}

double ss_abs_cents_to_hz(int cents) {
	if(!abscent_initialized) init_abscent_table();
	if(cents < ABSCENT_MIN || cents > ABSCENT_MAX)
		return 440.0 * pow(2.0, (cents - 6900) / 1200.0);
	return (double)abscent_table[cents - ABSCENT_MIN];
}

/* ── Centibel attenuation -> gain lookup table ──────────────────────────────
 *   centibelAttenuationToGain(db) = 10^(-cb/200)
 *   Range: -16600 to 16000, stored at 1 centibel precision
 *   i.e., index = (cb - MIN_CENTIBELS)
 */
#define MIN_CENTIBELS (-16600)
#define MAX_CENTIBELS (16000)
#define CENTIBEL_SIZE ((MAX_CENTIBELS - MIN_CENTIBELS) + 1)

static float *centibel_table = NULL;
static bool centibel_initialized = false;

static void init_centibel_table(void) {
	if(centibel_initialized) return;
	centibel_table = (float *)malloc(CENTIBEL_SIZE * sizeof(float));
	if(!centibel_table) return;
	for(int i = 0; i < CENTIBEL_SIZE; i++) {
		double cb = ((double)MIN_CENTIBELS + (double)i);
		centibel_table[i] = (float)pow(10.0, -cb / 200.0);
	}
	centibel_initialized = true;
}

/* Takes a double: the caller's centibel value is a double everywhere it is
 * computed, and rounding it to float first moved values sitting just under an
 * integer onto the other side of it.  The table is indexed by whole centibels,
 * so that lands on the neighbouring entry and the gain steps a block early --
 * audible on the grid as a note-dependent loss on an otherwise exact render.
 *
 * Truncation is toward zero rather than floor, matching upstream's `| 0`. */
double ss_centibel_attenuation_to_gain(double centibels) {
	if(!centibel_initialized) init_centibel_table();
	if(!centibel_table) return pow(10.0, -centibels / 200.0);
	int idx = (int)(centibels - MIN_CENTIBELS);
	if(idx < 0) idx = 0;
	if(idx >= CENTIBEL_SIZE) idx = CENTIBEL_SIZE - 1;
	return (double)centibel_table[idx];
}

/* ── Modulator curves ───────────────────────────────────────────────── */

static bool modcurve_initialized = false;

enum { MODULATOR_RESOLUTION = 16384 };
enum { MOD_CURVE_TYPES_AMOUNT = 4 };

/**
 * Unipolar positive
 * unipolar negative
 * bipolar positive
 * bipolar negative
 * that's 4
 */
enum { MOD_SOURCE_TRANSFORM_POSSIBILITIES = 4 };

static float concave[MODULATOR_RESOLUTION + 1];
static float convex[MODULATOR_RESOLUTION + 1];

static float precomputed_transforms[MODULATOR_RESOLUTION * MOD_SOURCE_TRANSFORM_POSSIBILITIES * MOD_CURVE_TYPES_AMOUNT];

static float get_modulator_curve_value(int transform, SS_ModulatorCurveType curve, float value) {
	const bool is_bipolar = !!(transform & 2);
	const bool is_negative = !!(transform & 1);

	if(is_negative) {
		value = 1 - value;
	}
	switch(curve) {
		case SS_MODCURVE_LINEAR:
			if(is_bipolar) {
				/* Bipolar curve */
				return value * 2.0f - 1.0f;
			}
			return value;

		case SS_MODCURVE_SWITCH:
			/* Switch */
			value = value > 0.5f ? 1.0f : 0;
			if(is_bipolar) {
				/* Multiply */
				return value * 2.0f - 1.0f;
			}
			return value;

		case SS_MODCURVE_CONCAVE:
			/* Look up the value */
			if(is_bipolar) {
				value = value * 2.0f - 1.0f;
				if(value < 0) {
					return value >= -1.0f ? -concave[(int)(value * (float)-MODULATOR_RESOLUTION)] : -1.0f;
				}
			}
			return value <= 1.0f ? concave[(int)(value * (float)MODULATOR_RESOLUTION)] : 1.0f;

		case SS_MODCURVE_CONVEX:
			/* Look up the value */
			if(is_bipolar) {
				value = value * 2.0f - 1.0f;
				if(value < 0) {
					return value >= -1.0f ? -convex[(int)(value * (float)-MODULATOR_RESOLUTION)] : -1.0f;
				}
			}
			return value <= 1.0f ? convex[(int)(value * (float)MODULATOR_RESOLUTION)] : 1.0f;
	}

	/* Should never be reached */
	return 0;
}

void init_modcurve_table(void) {
	if(modcurve_initialized) return;
	concave[0] = 0;
	concave[MODULATOR_RESOLUTION] = 1;
	convex[0] = 0;
	convex[MODULATOR_RESOLUTION] = 1;
	for(int i = 1; i < MODULATOR_RESOLUTION; i++) {
		const float x = ((-200.0f * 2.0f) / 960.0f) * log10f((float)i / (float)MODULATOR_RESOLUTION);
		convex[i] = 1.0f - x;
		concave[MODULATOR_RESOLUTION - i] = x;
	}
	for(int curve_type = 0; curve_type < MOD_CURVE_TYPES_AMOUNT; curve_type++) {
		for(int transform_type = 0; transform_type < MOD_SOURCE_TRANSFORM_POSSIBILITIES; transform_type++) {
			const int table_index = MODULATOR_RESOLUTION * (curve_type * MOD_CURVE_TYPES_AMOUNT + transform_type);
			for(int value = 0; value < MODULATOR_RESOLUTION; value++) {
				precomputed_transforms[table_index + value] = get_modulator_curve_value(transform_type, (SS_ModulatorCurveType)curve_type, (float)value / (float)MODULATOR_RESOLUTION);
			}
		}
	}
	modcurve_initialized = true;
}

/* Convex attack table (1000 entries), computed once at init. */
static float convex_attack_table[1000];
static bool convex_initialized = false;

static void init_convex_table(void) {
	if(convex_initialized) return;
	if(!modcurve_initialized) init_modcurve_table();
	/* Upstream CONVEX_ATTACK resamples the 16384-point convex modulator
	 * curve: table[i] = convex[trunc(i/1000*16384)], sampled slightly BELOW
	 * each i/1000 point. Computing the closed form at exact i/1000 biases the
	 * ramp high (up to 0.002 at the steep end) and drifts the phase of
	 * pitch-driven mod envelopes; entry 999 is ~0.9998, not 1. The base curve
	 * must be evaluated in double like upstream (its 16384-point table is a
	 * Float32Array of double-computed values), NOT resampled from the
	 * float-math modcurve table. */
	convex_attack_table[0] = 0.0f;
	for(int i = 1; i < 1000; i++) {
		const int j = (int)(((double)i / 1000.0) * (double)MODULATOR_RESOLUTION);
		double x = ((-200.0 * 2.0) / 960.0) * log10((double)j / (double)MODULATOR_RESOLUTION);
		if(x > 1.0) x = 1.0;
		convex_attack_table[i] = (float)(1.0 - x);
	}
	convex_initialized = true;
}

double ss_convex_attack(int index_0_to_999) {
	if(!convex_initialized) init_convex_table();
	if(index_0_to_999 < 0) index_0_to_999 = 0;
	if(index_0_to_999 > 999) index_0_to_999 = 999;
	return (double)convex_attack_table[index_0_to_999];
}

float ss_modcurve_get_value(int transform_type, SS_ModulatorCurveType curve_type, int index_0_to_16_383) {
	if(!modcurve_initialized) init_modcurve_table();
	return precomputed_transforms[MODULATOR_RESOLUTION * (curve_type * MOD_CURVE_TYPES_AMOUNT + transform_type) + index_0_to_16_383];
}

/* ── Pan tables ─────────────────────────────────────────────────────────── */

/* Double, and the cosine taken in double: the table itself is float32, as
 * upstream's Float32Array is, but upstream computes each entry with Math.cos
 * and only rounds on the store.  Computing it with cosf instead rounds the
 * constant, the division and the cosine, and the result is a per-voice gain
 * error on every note. */
static const double HALF_PI = M_PI / 2.0;

enum { MIN_PAN = -500 };
enum { MAX_PAN = 500 };
enum { PAN_RESOLUTION = MAX_PAN - MIN_PAN };

float ss_panTableLeft[PAN_RESOLUTION + 1];
float ss_panTableRight[PAN_RESOLUTION + 1];
bool pan_table_initialized = false;

/* Initialize pan lookup tables */
void ss_init_pan_table(void) {
	if(pan_table_initialized) return;
	for(int pan = MIN_PAN; pan <= MAX_PAN; pan++) {
		/* Clamp to 0-1 */
		const double realPan = (double)(pan - MIN_PAN) / (double)PAN_RESOLUTION;
		const int tableIndex = pan - MIN_PAN;
		ss_panTableLeft[tableIndex] = (float)cos(HALF_PI * realPan);
		ss_panTableRight[tableIndex] = (float)sin(HALF_PI * realPan);
	}
	pan_table_initialized = true;
}

/* ── Lanczos tables ─────────────────────────────────────────────────────── */

enum { LANCZOS_RADIUS = 2 };
static inline double lanczos(double d) {
	if(d == 0.) return 1.;
	if(fabs(d) > (double)LANCZOS_RADIUS) return 0.;
	double dr = (d * M_PI) / (double)LANCZOS_RADIUS;
	return sin(d) * sin(dr) / (d * dr);
}

enum { LANCZOS_MIN = -1000 * LANCZOS_RADIUS };
enum { LANCZOS_MAX = 1000 * LANCZOS_RADIUS };
enum { LANCZOS_COUNT = LANCZOS_MAX - LANCZOS_MIN + 1 };
enum { LANCZOS_SCALE = 1000 };
static double lanczos_table[LANCZOS_COUNT];
static bool lanczos_table_initialized = false;

static void init_lanczos_table(void) {
	if(lanczos_table_initialized) return;
	for(int i = 0; i < LANCZOS_COUNT; i++) {
		double real_lanczos_value = ((double)(i + LANCZOS_MIN) / (double)LANCZOS_SCALE);
		lanczos_table[i] = lanczos(real_lanczos_value);
	}
	lanczos_table_initialized = true;
}

double ss_lanczos(double d) {
	init_lanczos_table();
	if(d == 0.) return 1.;
	/* if(fabs(d) > (double)LANCZOS_RADIUS) return 0.; */
	const unsigned int index = (unsigned int)((int)(d * (double)LANCZOS_SCALE) - LANCZOS_MIN);
	if(index >= LANCZOS_COUNT) return 0.;
	return lanczos_table[index];
}

/* ── One-time initializer for all lookup tables ─────────────────────────── */

extern void ss_lowpass_ensure_cache(void);
extern void ss_init_insertion_pan_tables(void);
extern void ss_sinc_table_init(void);
extern void ss_modcurve_sfe_init(void);
extern void ss_dsp_sinc_table_init(void);
extern void ss_gs_sinc_table_init(void);

static void init_all_tables(void) {
	init_timecent_table();
	init_abscent_table();
	init_centibel_table();
	init_convex_table();
	init_modcurve_table();
	init_lanczos_table();
	ss_init_pan_table();
	ss_init_insertion_pan_tables();
	ss_lowpass_ensure_cache();
	ss_sinc_table_init();
	ss_modcurve_sfe_init();
	ss_dsp_sinc_table_init();
	ss_gs_sinc_table_init();
}

#if defined(__linux__) || defined(__APPLE__)

#include <pthread.h>

void ss_unit_converter_init(void) {
	static pthread_once_t once = PTHREAD_ONCE_INIT;
	pthread_once(&once, init_all_tables);
}

#elif defined(_WIN32)

#include <windows.h>

static BOOL CALLBACK init_all_tables_once(PINIT_ONCE once, PVOID param, PVOID *context) {
	(void)once;
	(void)param;
	(void)context;
	init_all_tables();
	return TRUE;
}

void ss_unit_converter_init(void) {
	static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
	InitOnceExecuteOnce(&once, init_all_tables_once, NULL, NULL);
}

#else
#error No one-time initialization! Please feel free to contribute one!
#endif
