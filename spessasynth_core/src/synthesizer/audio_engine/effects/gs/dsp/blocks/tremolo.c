/*
 * tremolo.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/tremolo.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>

#include "tremolo.h"

#define TREMOLO_SMOOTHER_HZ 50.0

double ss_efx_tremolo_rest(double depth) {
	return floor((127.0 - round(128.0 * depth)) / 2.0) / 64.0;
}
static double parabolic_sine(double phase) {
	return 4.0 * phase * (1.0 - fabs(phase));
}

void ss_efx_tremolo_init(SS_EFXTremolo *t, double sr) {
	ss_gs_lfo_init(&t->lfo, sr);
	t->smoothing = 1.0 - exp((-2.0 * M_PI * TREMOLO_SMOOTHER_HZ) / sr);
	t->pan = false;
	t->wave = 0;
	t->depth = 0;
	t->rest = 1;
	t->smoothed = 0;
	t->left = 1;
	t->right = 1;
}
void ss_efx_tremolo_set_pan(SS_EFXTremolo *t, bool pan) { t->pan = pan; }
void ss_efx_tremolo_set_wave(SS_EFXTremolo *t, int wave) { t->wave = wave; }
void ss_efx_tremolo_set_rate(SS_EFXTremolo *t, double hz) { ss_gs_lfo_set_rate(&t->lfo, hz); }
void ss_efx_tremolo_set_depth(SS_EFXTremolo *t, double depth) {
	t->depth = depth;
	t->rest = ss_efx_tremolo_rest(depth);
}
void ss_efx_tremolo_process(SS_EFXTremolo *t) {
	const double phase = ss_gs_lfo_process(&t->lfo);
	double w;
	switch(t->wave) {
		case 0: w = 2.0 * fabs(phase) - 1.0; break;   /* triangle */
		case 1: w = phase >= 0 ? 1.0 : -1.0; break;    /* square */
		case 2: w = parabolic_sine(phase); break;      /* sine */
		case 3: w = phase; break;                      /* saw up */
		default: w = -phase; break;                    /* saw down */
	}
	t->smoothed += t->smoothing * (w - t->smoothed);
	const double up = 0.5 + 0.5 * t->smoothed;
	t->left = t->depth * up + t->rest;
	t->right = t->pan ? t->depth * (1.0 - up) + t->rest : t->left;
}
void ss_efx_tremolo_clear(SS_EFXTremolo *t) {
	ss_gs_lfo_clear(&t->lfo);
	t->smoothed = 0;
}
