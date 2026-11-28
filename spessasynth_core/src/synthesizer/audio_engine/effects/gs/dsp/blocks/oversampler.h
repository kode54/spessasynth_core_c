/*
 * oversampler.h
 * Twice the rate around a nonlinear stage: up makes two samples at the
 * double rate, down takes two back, both through the same Kaiser-windowed
 * half-band sinc. Port of upstream
 * effects/gs/implementation/dsp/blocks/oversampler.ts.
 */
#ifndef SS_GS_BLOCKS_OVERSAMPLER_H
#define SS_GS_BLOCKS_OVERSAMPLER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SS_EFX_OS_TAPS 31
typedef struct {
	double taps[SS_EFX_OS_TAPS], input[SS_EFX_OS_TAPS], doubled[SS_EFX_OS_TAPS];
	double first, second;
} SS_EFXOversampler;

void ss_efx_oversampler_init(SS_EFXOversampler *o);
void ss_efx_oversampler_up(SS_EFXOversampler *o, double x);
double ss_efx_oversampler_down(SS_EFXOversampler *o, double first, double second);
void ss_efx_oversampler_clear(SS_EFXOversampler *o);

#endif /* SS_GS_BLOCKS_OVERSAMPLER_H */
