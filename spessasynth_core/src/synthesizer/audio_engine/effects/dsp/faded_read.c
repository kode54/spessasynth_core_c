/*
 * faded_read.c
 * Port of upstream effects/dsp/faded_read.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>

#include "faded_read.h"

/* ── FadedRead ───────────────────────────────────────────────────────────── */

void ss_dsp_faded_init(SS_DSPFadedRead *f, SS_DSPDelay *line, double sampleRate, bool bandLimited) {
	f->line = line;
	ss_dsp_fixed_init(&f->a, bandLimited);
	ss_dsp_fixed_init(&f->b, bandLimited);
	f->current = &f->a; f->previous = &f->b;
	f->changing = false; f->waiting = false;
	f->seen = 0; f->gain = 1;
	f->step = 1 / (SS_DSP_FADE_SECONDS * sampleRate);
	f->delay = 0;
}
static void faded_apply_now(SS_DSPFadedRead *f) {
	f->waiting = false; f->changing = false; f->gain = 1;
	ss_dsp_fixed_set(f->current, f->delay);
}
static void faded_change(SS_DSPFadedRead *f) {
	if(ss_dsp_delay_empty(f->line)) {
		faded_apply_now(f);
	} else {
		if(!f->changing) f->seen = f->line->written;
		f->waiting = true; f->changing = true;
	}
}
void ss_dsp_faded_set(SS_DSPFadedRead *f, double delay) {
	/* An empty line gives up a running fade, even back to the same delay. */
	if(delay == f->delay && !ss_dsp_delay_empty(f->line)) return;
	f->delay = delay;
	faded_change(f);
}
static double faded_fade(SS_DSPFadedRead *f) {
	const uint32_t samples = (f->line->written - f->seen) & SS_DSP_WRITTEN_MASK;
	f->seen = f->line->written;
	if(samples > 1) { faded_apply_now(f); return 1; }
	if(f->gain == 1) {
		if(!f->waiting) { f->changing = false; return 1; }
		f->waiting = false;
		SS_DSPFixedRead *tmp = f->previous; f->previous = f->current; f->current = tmp;
		ss_dsp_fixed_set(f->current, f->delay);
		f->gain = 0;
	}
	const double g = f->gain;
	f->gain = fmin(1, g + f->step);
	return g;
}
double ss_dsp_faded_read(SS_DSPFadedRead *f) {
	if(!f->changing) return ss_dsp_fixed_read(f->current, f->line);
	const double gain = faded_fade(f);
	const double y = ss_dsp_fixed_read(f->current, f->line);
	if(gain == 1) return y;
	const double old = ss_dsp_fixed_read(f->previous, f->line);
	return old + gain * (y - old);
}

/* ── FadedGridRead ───────────────────────────────────────────────────────── */

void ss_dsp_faded_grid_init(SS_DSPFadedGridRead *f, SS_DSPDelay *line, double sampleRate,
                            double gridRate, int offset, bool bandLimited) {
	const double step = sampleRate / gridRate;
	f->line = line;
	ss_dsp_grid_init(&f->a, step, offset, bandLimited);
	ss_dsp_grid_init(&f->b, step, offset, bandLimited);
	f->current = &f->a; f->previous = &f->b;
	f->changing = false; f->waiting = false;
	f->seen = 0; f->gain = 1;
	f->step = 1 / (SS_DSP_FADE_SECONDS * sampleRate);
	f->base = 0; f->depth = 0; f->depth2 = 0;
}
static void faded_grid_apply(SS_DSPFadedGridRead *f, SS_DSPGridRead *read) {
	ss_dsp_grid_set(read, f->base, f->depth, f->depth2);
}
static void faded_grid_apply_now(SS_DSPFadedGridRead *f) {
	f->waiting = false; f->changing = false; f->gain = 1;
	faded_grid_apply(f, f->current);
}
static void faded_grid_change(SS_DSPFadedGridRead *f) {
	if(ss_dsp_delay_empty(f->line)) {
		faded_grid_apply_now(f);
	} else {
		if(!f->changing) f->seen = f->line->written;
		f->waiting = true; f->changing = true;
	}
}
void ss_dsp_faded_grid_set(SS_DSPFadedGridRead *f, double base, double depth, double depth2) {
	if(base == f->base && depth == f->depth && depth2 == f->depth2 &&
	   !ss_dsp_delay_empty(f->line)) return;
	f->base = base; f->depth = depth; f->depth2 = depth2;
	faded_grid_change(f);
}
void ss_dsp_faded_grid_jump(SS_DSPFadedGridRead *f, double base, double depth) {
	f->base = base; f->depth = depth; f->depth2 = 0;
	faded_grid_apply_now(f);
}
static double faded_grid_fade(SS_DSPFadedGridRead *f) {
	const uint32_t samples = (f->line->written - f->seen) & SS_DSP_WRITTEN_MASK;
	f->seen = f->line->written;
	if(samples > 1) { faded_grid_apply_now(f); return 1; }
	if(f->gain == 1) {
		if(!f->waiting) { f->changing = false; return 1; }
		f->waiting = false;
		SS_DSPGridRead *tmp = f->previous; f->previous = f->current; f->current = tmp;
		faded_grid_apply(f, f->current);
		f->gain = 0;
	}
	const double g = f->gain;
	f->gain = fmin(1, g + f->step);
	return g;
}
double ss_dsp_faded_grid_read(SS_DSPFadedGridRead *f, double position, double position2) {
	if(!f->changing) return ss_dsp_grid_read(f->current, f->line, position, position2);
	const double gain = faded_grid_fade(f);
	const double y = ss_dsp_grid_read(f->current, f->line, position, position2);
	if(gain == 1) return y;
	const double old = ss_dsp_grid_read(f->previous, f->line, position, position2);
	return old + gain * (y - old);
}
