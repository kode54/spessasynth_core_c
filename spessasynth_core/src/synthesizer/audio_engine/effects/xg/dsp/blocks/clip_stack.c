/*
 * clip_stack.c
 * Port of upstream effects/xg/implementation/dsp/blocks/clip_stack.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>

#include "clip_stack.h"
#include "../conversion.h"

static double clip_shape(const SS_XGClipStack *c, double a) {
#define CLIP(v) fmax(-1, fmin(1, (v)))
	return 0.2 * (CLIP(a) + CLIP(a * c->x1) + CLIP(a * c->x2) + CLIP(a * c->x3) + CLIP(a * c->x4));
#undef CLIP
}
void ss_xg_clip_stack_init(SS_XGClipStack *c, double sampleRate) {
	c->oversampled = sampleRate < SS_XG_GRID_RATE;
	if(c->oversampled) ss_dsp_oversampler_init(&c->os);
	c->latency = c->oversampled ? SS_DSP_OVERSAMPLER_LATENCY : 0;
	c->gain = 1; c->x1 = c->x2 = c->x3 = c->x4 = 1;
}
void ss_xg_clip_stack_set(SS_XGClipStack *c, double gain, double x) {
	c->x1 = x; c->x2 = x * x; c->x3 = c->x2 * x; c->x4 = c->x3 * x;
	const double slope = (1 + c->x1 + c->x2 + c->x3 + c->x4) / 5;
	c->gain = gain / slope;
}
double ss_xg_clip_stack_process(SS_XGClipStack *c, double x) {
	const double a = c->gain * x;
	if(c->oversampled) {
		ss_dsp_oversampler_up(&c->os, a);
		return ss_dsp_oversampler_down(&c->os, clip_shape(c, c->os.first), clip_shape(c, c->os.second));
	}
	return clip_shape(c, a);
}
void ss_xg_clip_stack_clear(SS_XGClipStack *c) {
	if(c->oversampled) ss_dsp_oversampler_clear(&c->os);
}
