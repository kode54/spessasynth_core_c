/*
 * oversampler.h
 * Twice the rate around a nonlinear stage: up makes two samples at the double
 * rate, down takes two back, both through the same Kaiser-windowed half-band sinc.
 * Port of upstream effects/dsp/oversampler.ts.
 */
#ifndef SS_DSP_OVERSAMPLER_H
#define SS_DSP_OVERSAMPLER_H

#define SS_DSP_OS_TAPS 31
/* The delay of up and down together, in samples of the normal rate (14.5). */
#define SS_DSP_OVERSAMPLER_LATENCY ((SS_DSP_OS_TAPS - 1) / 2.0 - 0.5)

typedef struct {
	double taps[SS_DSP_OS_TAPS], input[SS_DSP_OS_TAPS], doubled[SS_DSP_OS_TAPS];
	double first, second;
} SS_DSPOversampler;

void ss_dsp_oversampler_init(SS_DSPOversampler *o);
void ss_dsp_oversampler_up(SS_DSPOversampler *o, double x);
double ss_dsp_oversampler_down(SS_DSPOversampler *o, double first, double second);
void ss_dsp_oversampler_clear(SS_DSPOversampler *o);

#endif /* SS_DSP_OVERSAMPLER_H */
