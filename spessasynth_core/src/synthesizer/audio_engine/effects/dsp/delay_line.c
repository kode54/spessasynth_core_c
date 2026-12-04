/*
 * delay_line.c
 * Port of upstream effects/dsp/delay_line.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "delay_line.h"
#include "kaiser.h"

#define SINC_TAPS 16
#define SINC_PHASES 1024

/* One row of taps per fraction (0..1 in SINC_PHASES steps), normalized to unity at DC. */
static float SINC_TABLE[(SINC_PHASES + 1) * SINC_TAPS];
static bool sinc_table_ready;

static void build_sinc_table(void) {
	for(int phase = 0; phase <= SINC_PHASES; phase++) {
		float *const row = &SINC_TABLE[phase * SINC_TAPS];
		double sum = 0;
		for(int k = 0; k < SINC_TAPS; k++) {
			const double t = k - SS_DSP_SINC_NEWER - (double)phase / SINC_PHASES;
			const double sinc = t == 0 ? 1 : sin(M_PI * t) / (M_PI * t);
			const float v = (float)(sinc * ss_dsp_kaiser(t / (SINC_TAPS / 2.0), 8.0));
			row[k] = v;
			sum += v;
		}
		for(int k = 0; k < SINC_TAPS; k++) row[k] = (float)(row[k] / sum);
	}
	sinc_table_ready = true;
}

unsigned ss_dsp_delay_size_for(unsigned maxDelay) {
	unsigned size = 2;
	while(size < maxDelay + SINC_TAPS - SS_DSP_SINC_NEWER + 2) size *= 2;
	return size;
}
void ss_dsp_delay_init(SS_DSPDelay *d, unsigned maxDelay) {
	const unsigned size = ss_dsp_delay_size_for(maxDelay);
	if(!sinc_table_ready) build_sinc_table();
	d->buf = (float *)calloc(size, sizeof(float));
	d->mask = size - 1;
	d->written = 0; d->cleared = 0; d->owns = true;
}
void ss_dsp_delay_init_view(SS_DSPDelay *d, float *buf, unsigned size) {
	if(!sinc_table_ready) build_sinc_table();
	d->buf = buf;
	d->mask = size - 1;
	d->written = 0; d->cleared = 0; d->owns = false;
}
void ss_dsp_delay_free(SS_DSPDelay *d) {
	if(d->owns) free(d->buf);
	d->buf = NULL;
}
bool ss_dsp_delay_empty(const SS_DSPDelay *d) { return d->written == d->cleared; }
void ss_dsp_delay_write(SS_DSPDelay *d, float x) {
	d->written = (d->written + 1) & SS_DSP_WRITTEN_MASK;
	d->buf[d->written & d->mask] = x;
}
float ss_dsp_delay_read(const SS_DSPDelay *d, unsigned delay) {
	return d->buf[(d->written - delay) & d->mask];
}
double ss_dsp_delay_read_linear(const SS_DSPDelay *d, double delay) {
	const unsigned whole = (unsigned)floor(delay);
	const float a = d->buf[(d->written - whole) & d->mask];
	const float b = d->buf[(d->written - whole - 1) & d->mask];
	return a + (b - a) * (delay - whole);
}
unsigned ss_dsp_sinc_row(double fraction) {
	return (unsigned)lround(fraction * SINC_PHASES) * SINC_TAPS;
}
double ss_dsp_delay_read_sinc_row(const SS_DSPDelay *d, unsigned newest, unsigned row) {
	const uint32_t start = d->written - newest;
	double y = 0;
	for(int k = 0; k < SINC_TAPS; k++)
		y += SINC_TABLE[row + k] * d->buf[(start - k) & d->mask];
	return y;
}
double ss_dsp_delay_read_sinc(const SS_DSPDelay *d, double delay) {
	const double whole = floor(delay);
	const double fraction = delay - whole;
	if(fraction == 0 && whole >= 0) return d->buf[(d->written - (unsigned)whole) & d->mask];
	if(whole < SS_DSP_SINC_NEWER) return ss_dsp_delay_read_lagrange(d, delay);
	return ss_dsp_delay_read_sinc_row(d, (unsigned)whole - SS_DSP_SINC_NEWER,
	                                  ss_dsp_sinc_row(fraction));
}
double ss_dsp_delay_read_lagrange(const SS_DSPDelay *d, double delay) {
	if(delay <= 0) return d->buf[d->written & d->mask];
	const unsigned whole = (unsigned)floor(delay);
	const double m = delay - whole;
	if(m == 0) return d->buf[(d->written - whole) & d->mask];
	const unsigned first = whole > 1 ? whole - 1 : 0;
	const double t = delay - first;
	const uint32_t p = d->written - first;
	const double x0 = d->buf[p & d->mask];
	const double x1 = d->buf[(p - 1) & d->mask];
	const double x2 = d->buf[(p - 2) & d->mask];
	const double x3 = d->buf[(p - 3) & d->mask];
	return (-x0 * (t - 1) * (t - 2) * (t - 3)) / 6 +
		(x1 * t * (t - 2) * (t - 3)) / 2 -
		(x2 * t * (t - 1) * (t - 3)) / 2 +
		(x3 * t * (t - 1) * (t - 2)) / 6;
}
void ss_dsp_delay_clear(SS_DSPDelay *d) {
	if(d->buf) memset(d->buf, 0, (size_t)(d->mask + 1) * sizeof(float));
	d->written = (d->written + 2) & SS_DSP_WRITTEN_MASK;
	d->cleared = d->written;
}
