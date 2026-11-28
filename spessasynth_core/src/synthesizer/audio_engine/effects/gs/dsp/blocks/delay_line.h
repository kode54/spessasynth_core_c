/*
 * delay_line.h
 * A delay line in samples (power-of-two buffer). Write one sample, then read
 * any delay up to the length it was made with. A delay of 0 reads the sample
 * just written. Reads interpolate whole, band-limited (sinc), Lagrange or on a
 * 32 kHz grid. Port of upstream
 * effects/gs/implementation/dsp/blocks/delay_line.ts.
 */
#ifndef SS_GS_BLOCKS_DELAY_LINE_H
#define SS_GS_BLOCKS_DELAY_LINE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct { float *buf; unsigned mask, pos; } SS_GSDelay;

void ss_gs_delay_init(SS_GSDelay *d, unsigned maxDelay);
void ss_gs_delay_free(SS_GSDelay *d);
void ss_gs_delay_write(SS_GSDelay *d, float x);
float ss_gs_delay_read(const SS_GSDelay *d, unsigned delay);
float ss_gs_delay_read_linear(const SS_GSDelay *d, double delay);
/* Band-limited (Kaiser sinc, 16 taps).  Whole delays read directly; delays
 * shorter than the interpolator's newer taps fall back to Lagrange. */
float ss_gs_delay_read_sinc(const SS_GSDelay *d, double delay);
/* 4-point Lagrange: needs no samples newer than the read, so it is safe for
 * the short delays inside a loop.  A non-positive delay reads the newest. */
float ss_gs_delay_read_lagrange(const SS_GSDelay *d, double delay);
/* A read between whole 32 kHz samples, linear like the hardware's, each of
 * the two points band-limited at the host rate.  offset is host samples taken
 * off both points (1 for a read before the write). */
float ss_gs_delay_read_grid(const SS_GSDelay *d, double delay, double step,
                            int offset);
void ss_gs_delay_clear(SS_GSDelay *d);

#endif /* SS_GS_BLOCKS_DELAY_LINE_H */
