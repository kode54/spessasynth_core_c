/*
 * delay_line.h
 * A delay line in samples (power-of-two buffer). Write one sample, then read
 * any delay up to the length it was made with. A delay of 0 reads the sample
 * just written. Port of upstream
 * effects/gs/implementation/dsp/blocks/delay_line.ts (the whole and linear
 * reads; the band-limited sinc read is not needed here).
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
void ss_gs_delay_clear(SS_GSDelay *d);

#endif /* SS_GS_BLOCKS_DELAY_LINE_H */
