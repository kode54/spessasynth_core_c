/*
 * delay_line.h
 * A delay line in samples (power-of-two buffer). Write one sample, then read any
 * delay up to the length it was made with. Reads interpolate whole, linear,
 * band-limited (Kaiser sinc) or 4-point Lagrange. The grid read lives in grid_read.
 * `written` is a sample counter (separate from the buffer index) so a read can tell
 * it missed a sample and an empty line can take a new delay without a click.
 * Port of upstream effects/dsp/delay_line.ts.
 */
#ifndef SS_DSP_DELAY_LINE_H
#define SS_DSP_DELAY_LINE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The band-limited read's samples newer than its delay; shorter delays use Lagrange. */
#define SS_DSP_SINC_NEWER 7
/* written wraps after 2^30 samples; every line's size is a smaller power of two. */
#define SS_DSP_WRITTEN_MASK ((1u << 30) - 1)

typedef struct {
	float *buf;        /* power-of-two samples; owned or a DelayMemory view */
	unsigned mask;     /* buf length - 1 */
	uint32_t written;  /* samples written, masked to SS_DSP_WRITTEN_MASK */
	uint32_t cleared;  /* written at the last clear */
	bool owns;         /* free buf on free() */
} SS_DSPDelay;

/* The buffer size a line needs for a delay, with room for the sinc read's older taps. */
unsigned ss_dsp_delay_size_for(unsigned maxDelay);
void ss_dsp_delay_init(SS_DSPDelay *d, unsigned maxDelay);          /* own buffer */
void ss_dsp_delay_init_view(SS_DSPDelay *d, float *buf, unsigned size); /* DelayMemory view */
void ss_dsp_delay_free(SS_DSPDelay *d);
bool ss_dsp_delay_empty(const SS_DSPDelay *d);
void ss_dsp_delay_write(SS_DSPDelay *d, float x);
float ss_dsp_delay_read(const SS_DSPDelay *d, unsigned delay);
double ss_dsp_delay_read_linear(const SS_DSPDelay *d, double delay);
double ss_dsp_delay_read_sinc(const SS_DSPDelay *d, double delay);
/* The band-limited read of a fixed fractional delay: newest = whole delay - SINC_NEWER. */
double ss_dsp_delay_read_sinc_row(const SS_DSPDelay *d, unsigned newest, unsigned row);
double ss_dsp_delay_read_lagrange(const SS_DSPDelay *d, double delay);
void ss_dsp_delay_clear(SS_DSPDelay *d);
/* The sinc table row for a fraction of a sample (0..1). */
unsigned ss_dsp_sinc_row(double fraction);

#endif /* SS_DSP_DELAY_LINE_H */
