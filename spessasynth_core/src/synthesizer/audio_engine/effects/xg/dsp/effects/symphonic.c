/*
 * symphonic.c
 * Port of upstream effects/xg/implementation/dsp/effects/symphonic.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>

#include "symphonic.h"
#include "../blocks/input_eq.h"
#include "../blocks/modulated_line.h"
#include "../conversion.h"
#include "../../../dsp/lfo.h"

#define TAP_SPACING 64
#define SYM_EQ_RANGES {5, 4, 40}, {6, 52, 76}, {7, 28, 58}, {8, 52, 76}, {10, 14, 54}, {11, 52, 76}, {12, 10, 120}

typedef struct {
	SS_XGEffect base;
	SS_XGInputEQ eq;
	SS_XGModulatedLine line;
	SS_DSPLfo slow, fast;
} Symphonic;

static const int16_t SYM_DEFAULTS[16] = { 12, 25, 16, 0, 0, 28, 64, 46, 64, 127, 46, 64, 10, 0, 0, 0 };
static const SS_XGParamRange SYM_RANGES[] = { {9, 1, 127}, SYM_EQ_RANGES, {-1, 0, 0} };

static void sym_update(SS_XGEffect *e) {
	Symphonic *t = (Symphonic *)e;
	const int16_t *p = e->parameters;
	ss_xg_input_eq_set(&t->eq, p);
	const double hz = ss_xg_lfo_frequency(p[0]);
	ss_dsp_lfo_set_rate(&t->slow, hz);
	ss_dsp_lfo_set_rate(&t->fast, 8 * hz);
	const double base = 2 + ss_xg_offset_samples(p[2]);
	const double slowDepth = ss_xg_symphonic_slow_sweep(p[1]);
	const double fastDepth = ss_xg_symphonic_fast_sweep(p[1]);
	ss_xg_modulated_line_set_tap(&t->line, 0, base, slowDepth, fastDepth);
	ss_xg_modulated_line_set_tap(&t->line, 1, base + 2 * TAP_SPACING, slowDepth, fastDepth);
	ss_xg_modulated_line_set_tap(&t->line, 2, base + TAP_SPACING, slowDepth, fastDepth);
}
static void sym_render(SS_XGEffect *e, const float *iL, const float *iR, float *oL, float *oR, int n) {
	Symphonic *t = (Symphonic *)e;
	for(int i = 0; i < n; i++) {
		const double l = ss_xg_input_eq_process_left(&t->eq, iL[i]);
		const double r = ss_xg_input_eq_process_right(&t->eq, iR[i]);
		const double p = ss_dsp_lfo_process(&t->slow);
		const double q = ss_dsp_lfo_process(&t->fast);
		t->line.position[0] = ss_dsp_bent_triangle(p);
		t->line.position2[0] = fabs(q);
		t->line.position[1] = ss_dsp_bent_triangle(ss_dsp_wrap_phase(p + 2.0 / 3));
		t->line.position2[1] = fabs(ss_dsp_wrap_phase(q + 2.0 / 3));
		t->line.position[2] = ss_dsp_bent_triangle(ss_dsp_wrap_phase(p - 2.0 / 3));
		t->line.position2[2] = fabs(ss_dsp_wrap_phase(q - 2.0 / 3));
		ss_xg_modulated_line_read(&t->line, 3);
		ss_xg_modulated_line_write(&t->line, 0.5 * (l + r));
		oL[i] = (float)(l * e->dry + (t->line.output[0] + t->line.output[2]) * e->wet);
		oR[i] = (float)(r * e->dry + (t->line.output[1] + t->line.output[2]) * e->wet);
	}
}
static void sym_clear(SS_XGEffect *e) {
	Symphonic *t = (Symphonic *)e;
	ss_xg_input_eq_clear(&t->eq);
	ss_xg_modulated_line_clear(&t->line);
	t->slow.phase = SS_XG_LFO_START;
	t->fast.phase = SS_XG_LFO_START;
}
static void sym_destroy(SS_XGEffect *e) {
	ss_xg_modulated_line_free(&((Symphonic *)e)->line);
	free(e);
}
SS_XGEffect *ss_xg_symphonic_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock block) {
	Symphonic *t = (Symphonic *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	ss_xg_effect_init(&t->base, sr, m, block);
	t->base.type = 0x4400;
	t->base.defaults = SYM_DEFAULTS;
	t->base.ranges = SYM_RANGES;
	t->base.mix_law = SS_XG_MIX_EQUAL_POWER;
	t->base.update = sym_update; t->base.render = sym_render;
	t->base.clear = sym_clear; t->base.destroy = sym_destroy;
	ss_xg_input_eq_init(&t->eq, sr, 5, 10);
	ss_dsp_lfo_init(&t->slow, sr);
	ss_dsp_lfo_init(&t->fast, sr);
	const unsigned longest = 2 + 2 * TAP_SPACING + SS_XG_LONGEST_OFFSET +
		ss_xg_symphonic_slow_sweep(127) + ss_xg_symphonic_fast_sweep(127);
	ss_xg_modulated_line_init(&t->line, sr, m, 3, longest, false);
	ss_xg_effect_reset(&t->base);
	return &t->base;
}
