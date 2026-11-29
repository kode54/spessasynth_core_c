/*
 * noise_generator.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/noise_generator.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <string.h>

#include "noise_generator.h"
#include "../hardware.h"

/* The LPF column's low pass per step (value >> 3): the hardware's bytes (gain
 * A over 128 on both taps, pole B over 128). The last step (13.5 kHz) is off. */
static const int CUTOFF_A[16] = { 3, 4, 5, 6, 7, 9, 11, 14, 18, 21, 26, 31, 37, 45, 53, 64 };
static const int CUTOFF_B[16] = { 122, 120, 118, 116, 113, 109, 105, 100, 93, 86, 77, 66, 53, 39, 22, 0 };

/* The disc's turn words per type (LP, EP, SP, RND): 0.555, 0.750 and 1.299
 * turns per second. */
static const int DISC_WORDS[4] = { 0x048c, 0x0624, 0x0aa4, 0x048c };
/* The hum's words per type: 50 and 60 Hz. */
static const int HUM_WORDS[2] = { 0x0666, 0x07ae };

/* The disc's click window: the click sounds while the rotation phase is this
 * close to its wrap. */
#define CLICK_WINDOW (0.5 / (0.50006103515625 + 1e-5))
/* The hardware program's tiny offset against denormals, added after its clamps
 * and wraps. */
#define NOISE_OFFSET ((float)1e-8)
/* The memory the hardware program starts from. */
#define NOISE_SEED ((float)1e-5)
/* The 1/8 that the white noise recursion adds through two delayed copies (0.297
 * in all). The copies still hold the memory's seed for the first two samples. */
#define WHITE_EIGHTH ((float)(0.125 + 1e-8))

/* Wraps a phase to -1 to 1 in float precision with the offset, as the hardware
 * program does. */
static double ss_noise_wrap32(double x) {
	double v = (float)((float)x + NOISE_OFFSET);
	while(v < -1) v = (float)(v + 2);
	while(v >= 1) v = (float)(v - 2);
	return v;
}

/* The program's saturating step: in float with the offset, clamped to full
 * scale. */
static double ss_noise_clamp32(double x) {
	float v = (float)x + NOISE_OFFSET;
	if(v > 1) return 1;
	if(v < -1) return -1;
	return v;
}

void ss_gs_column_low_pass(SS_GSFirstOrder *f, int value, bool off) {
	const int step = value >> 3;
	if(off && step == 15) {
		ss_gs_fo_gain(f, 127.0 / 128.0);
		return;
	}
	const double pole = CUTOFF_B[step] / 128.0;
	ss_gs_fo_lowpass(f,
		(SS_GS_HARDWARE_RATE / M_PI) * atan((1 - pole) / (1 + pole)),
		(2 * CUTOFF_A[step]) / 128.0 / (1 - pole));
}

void ss_gs_column_high_pass(SS_GSFirstOrder *f, int value) {
	const int step = value >> 3;
	const double pole = CUTOFF_B[step] / 128.0;
	ss_gs_fo_highpass_gain(f,
		(SS_GS_HARDWARE_RATE / M_PI) * atan((1 - pole) / (1 + pole)),
		(2 * (128 - CUTOFF_A[step])) / 128.0 / (1 + pole));
}

/* The white noise of this sample, -1 to 1. */
static double ss_noise_white(SS_LoFiNoise *g) {
	if(!g->exactWhite) {
		uint32_t r = g->random32;
		r ^= r << 13;
		r ^= r >> 17;
		r ^= r << 5;
		g->random32 = r;
		return (double)(int32_t)r / 2147483648.0;
	}
	/* The hardware's white noise: a wrapped second order recursion, chaotic and
	 * close to uniform. It amplifies any rounding, so it runs in float
	 * precision in the hardware's order of operations. */
	const double first = g->whiteAge > 0 ? WHITE_EIGHTH : NOISE_SEED;
	const double second = g->whiteAge > 1 ? WHITE_EIGHTH : NOISE_SEED;
	g->whiteAge = g->whiteAge < 2 ? g->whiteAge + 1 : 2;
	const double constant = (float)(
		(double)(float)(0.25 * WHITE_EIGHTH)
		+ (double)(float)((float)(first * 1.5) + (float)(0.625 * second)));
	const double white = ss_noise_wrap32(
		(float)((double)(float)((float)(3 * g->white1) + constant)
			+ (double)(float)(0.25 * g->white2)));
	g->white2 = g->white1;
	g->white1 = white;
	return white;
}

void ss_lofi_noise_init(SS_LoFiNoise *n, double sample_rate) {
	ss_gs_fo_init(&n->whiteFilter, sample_rate);
	ss_gs_fo_init(&n->discFilter, sample_rate);
	ss_gs_fo_init(&n->humFilter, sample_rate);
	n->scale = SS_GS_HARDWARE_RATE / sample_rate;
	n->whiteGain = sqrt(1 / n->scale) / 32;
	/* The recursion loops every 89843 samples, which gets short at high rates,
	 * so other rates draw the same distribution from xorshift32 instead. */
	n->exactWhite = sample_rate == SS_GS_HARDWARE_RATE;
	n->sawWord = 0.03125;
}

void ss_lofi_noise_set_white(SS_LoFiNoise *n, bool pink, int low_pass, double level) {
	n->pink = pink;
	ss_gs_column_low_pass(&n->whiteFilter, low_pass, true);
	n->whiteLevel = level;
}

void ss_lofi_noise_set_disc(SS_LoFiNoise *n, int type, int low_pass, double level) {
	const double word = DISC_WORDS[type];
	n->discWord = (float)((float)(word / 8192.0) * 0.00048828125);
	n->random = type == 3;
	ss_gs_column_low_pass(&n->discFilter, low_pass, true);
	n->discLevel = level;
}

void ss_lofi_noise_set_hum(SS_LoFiNoise *n, int type, int low_pass, double level) {
	const double word = HUM_WORDS[type];
	n->humWord = (float)((float)(word / 8192.0) * 0.015625);
	ss_gs_column_low_pass(&n->humFilter, low_pass, true);
	n->humLevel = level;
}

double ss_lofi_noise_process(SS_LoFiNoise *n) {
	/* The phases step on the 32 kHz clock, with the program's own constants
	 * (its seeds included). */
	for(n->untilTick -= 1; n->untilTick < 1e-9; n->untilTick += 1 / n->scale) {
		n->saw = ss_noise_wrap32(n->saw + n->sawWord);
		n->hum = ss_noise_wrap32(n->hum + 1.5625e-7 + n->humWord);
		const int track = n->discTrack;
		n->disc[track] = ss_noise_wrap32(n->disc[track] + 4.8828e-9 + n->discWord);
		n->discTrack = 1 - track;
	}
	const double disc = n->disc[1 - n->discTrack];
	const double noise = (n->pink ? n->saw : 1) * ss_noise_white(n) * n->whiteGain;
	const double saw = ss_noise_clamp32(0.5 * fabs(n->saw));
	double click = ss_noise_clamp32(fabs(disc)) >= CLICK_WINDOW
		? 0.5 * saw + 0.125 : 0;
	if(n->random) {
		const double offset =
			2 * ss_noise_clamp32((127.0 / 128.0) * fabs(n->hum)) - disc + 5e-6;
		if(ss_noise_clamp32(fabs(ss_noise_wrap32(offset))) >= CLICK_WINDOW) click += 0.5 * saw;
	}
	const double hum = n->hum < 0 ? 1.0 / 16.0 : 0;
	n->output = n->whiteLevel * ss_gs_fo_process(&n->whiteFilter, (float)noise)
		+ n->discLevel * ss_gs_fo_process(&n->discFilter, (float)click)
		+ n->humLevel * ss_gs_fo_process(&n->humFilter, (float)hum);
	return n->output;
}

void ss_lofi_noise_clear(SS_LoFiNoise *n) {
	ss_gs_fo_clear(&n->whiteFilter);
	ss_gs_fo_clear(&n->discFilter);
	ss_gs_fo_clear(&n->humFilter);
	n->saw = n->hum = NOISE_SEED;
	n->disc[0] = n->disc[1] = NOISE_SEED;
	n->discTrack = 0;
	n->untilTick = 1;
	n->white1 = n->white2 = NOISE_SEED;
	n->whiteAge = 0;
	n->random32 = 1;
	n->output = 0;
}
