/*
 * kaiser.h
 * The Kaiser window shared by the band-limited interpolators (the oversampler
 * and the delay line's sinc read). Port of upstream effects/dsp/kaiser.ts.
 */
#ifndef SS_DSP_KAISER_H
#define SS_DSP_KAISER_H

double ss_dsp_bessel_i0(double x);
double ss_dsp_kaiser(double t, double beta); /* t is -1..1 across the window */

#endif /* SS_DSP_KAISER_H */
