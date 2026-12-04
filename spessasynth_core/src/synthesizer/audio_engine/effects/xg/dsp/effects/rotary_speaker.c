/*
 * rotary_speaker.c
 * Port of upstream effects/xg/implementation/dsp/effects/rotary_speaker.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>

#include "rotary_speaker.h"
#include "../blocks/input_eq.h"
#include "../blocks/modulated_line.h"
#include "../conversion.h"
#include "../../../dsp/lfo.h"

#define ROT_EQ_RANGES {5, 4, 40}, {6, 52, 76}, {7, 28, 58}, {8, 52, 76}, {10, 14, 54}, {11, 52, 76}, {12, 10, 120}

typedef struct {
	SS_XGEffect base;
	SS_XGInputEQ eq;
	SS_XGModulatedLine line;
	SS_DSPLfo lfo, double_lfo;
	double amplitude;
} Rotary;

static const int16_t ROT_DEFAULTS[16] = { 81, 35, 0, 0, 0, 24, 60, 45, 54, 127, 33, 52, 30, 0, 0, 0 };
static const SS_XGParamRange ROT_RANGES[] = { {9, 1, 127}, ROT_EQ_RANGES, {-1, 0, 0} };

static void rot_update(SS_XGEffect *e) {
	Rotary *t = (Rotary *)e;
	const int16_t *p = e->parameters;
	ss_xg_input_eq_set(&t->eq, p);
	const double hz = ss_xg_lfo_frequency(p[0]);
	ss_dsp_lfo_set_rate(&t->lfo, hz);
	ss_dsp_lfo_set_rate(&t->double_lfo, 2 * hz);
	const double sweep = ss_xg_pitch_sweep(p[1]);
	for(int tap = 0; tap < 4; tap++) ss_xg_modulated_line_set_tap(&t->line, tap, 1, sweep, 0);
	/* The amplitude depth saturates from 32 up. */
	t->amplitude = (0.5 * fmin(4 * p[1], 127)) / 127;
}
static void rot_render(SS_XGEffect *e, const float *iL, const float *iR, float *oL, float *oR, int n) {
	Rotary *t = (Rotary *)e;
	const double wet = e->wet * SS_XG_MODULATION_TAP_LEVEL;
	for(int i = 0; i < n; i++) {
		const double l = ss_xg_input_eq_process_left(&t->eq, iL[i]);
		const double r = ss_xg_input_eq_process_right(&t->eq, iR[i]);
		const double p = ss_dsp_lfo_process(&t->lfo);
		const double a = ss_dsp_bent_triangle(p);
		const double b = ss_dsp_bent_triangle(ss_dsp_wrap_phase(p + 2.0 / 3));
		const double c = ss_dsp_bent_triangle(ss_dsp_wrap_phase(p - 2.0 / 3));
		t->line.position[0] = a;
		t->line.position[1] = b;
		t->line.position[2] = c;
		t->line.position[3] = ss_dsp_bent_triangle(ss_dsp_wrap_phase(ss_dsp_lfo_process(&t->double_lfo) + 0.5));
		ss_xg_modulated_line_read(&t->line, 4);
		ss_xg_modulated_line_write(&t->line, 0.5 * (l + r));
		const double shared = t->line.output[2] * (1 - t->amplitude * c) + t->line.output[3];
		oL[i] = (float)(l * e->dry + (t->line.output[0] * (1 - t->amplitude * a) + shared) * wet);
		oR[i] = (float)(r * e->dry + (t->line.output[1] * (1 - t->amplitude * b) + shared) * wet);
	}
}
static void rot_clear(SS_XGEffect *e) {
	Rotary *t = (Rotary *)e;
	ss_xg_input_eq_clear(&t->eq);
	ss_xg_modulated_line_clear(&t->line);
	t->lfo.phase = SS_XG_LFO_START;
	t->double_lfo.phase = SS_XG_LFO_START;
}
static void rot_destroy(SS_XGEffect *e) {
	ss_xg_modulated_line_free(&((Rotary *)e)->line);
	free(e);
}
SS_XGEffect *ss_xg_rotary_speaker_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock block) {
	Rotary *t = (Rotary *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	ss_xg_effect_init(&t->base, sr, m, block);
	t->base.type = 0x4500;
	t->base.defaults = ROT_DEFAULTS;
	t->base.ranges = ROT_RANGES;
	t->base.mix_law = SS_XG_MIX_EQUAL_POWER;
	t->base.update = rot_update; t->base.render = rot_render;
	t->base.clear = rot_clear; t->base.destroy = rot_destroy;
	ss_xg_input_eq_init(&t->eq, sr, 5, 10);
	ss_dsp_lfo_init(&t->lfo, sr);
	ss_dsp_lfo_init(&t->double_lfo, sr);
	ss_xg_modulated_line_init(&t->line, sr, m, 4, 1 + ss_xg_pitch_sweep(127), false);
	t->amplitude = 0;
	ss_xg_effect_reset(&t->base);
	return &t->base;
}
