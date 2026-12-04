/*
 * clip_stack.h
 * The XG distortion waveshaper: the mean of five hard clippers whose input gains
 * step by the edge factor, oversampled 2x below 44.1 kHz. Port of upstream
 * effects/xg/implementation/dsp/blocks/clip_stack.ts.
 */
#ifndef SS_XG_DSP_BLOCKS_CLIP_STACK_H
#define SS_XG_DSP_BLOCKS_CLIP_STACK_H

#include <stdbool.h>
#include "../../../dsp/oversampler.h"

typedef struct {
	double latency;   /* host samples of delay (OVERSAMPLER_LATENCY when 2x, else 0) */
	double gain;      /* small-signal slope divided out */
	double x1, x2, x3, x4;
	bool oversampled;
	SS_DSPOversampler os;
} SS_XGClipStack;

void ss_xg_clip_stack_init(SS_XGClipStack *c, double sampleRate);
void ss_xg_clip_stack_set(SS_XGClipStack *c, double gain, double x);
double ss_xg_clip_stack_process(SS_XGClipStack *c, double x);
void ss_xg_clip_stack_clear(SS_XGClipStack *c);

#endif /* SS_XG_DSP_BLOCKS_CLIP_STACK_H */
