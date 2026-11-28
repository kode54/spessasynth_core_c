/*
 * kaiser.h
 * The Kaiser window shared by the band-limited interpolators (the oversampler
 * and the delay line's sinc read).  Port of upstream
 * effects/gs/implementation/dsp/blocks/kaiser.ts.
 */
#ifndef SS_GS_BLOCKS_KAISER_H
#define SS_GS_BLOCKS_KAISER_H

double ss_gs_bessel_i0(double x);
double ss_gs_kaiser(double t, double beta); /* t is -1..1 across the window */

#endif /* SS_GS_BLOCKS_KAISER_H */
