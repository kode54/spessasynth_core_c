/*
 * delay_line.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/delay_line.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "delay_line.h"
#include "kaiser.h"

/* The band-limited read: a Kaiser windowed sinc of 16 taps (beta 8), 7 of
 * them newer than the delay. */
#define SINC_TAPS 16
#define SINC_NEWER 7
#define SINC_PHASES 1024

/* One row of taps per fraction (0 to 1 in SINC_PHASES steps), each row
 * normalized to unity at DC. */
static float SINC_TABLE[(SINC_PHASES + 1) * SINC_TAPS];
static bool sinc_table_ready;

void ss_gs_sinc_table_init(void) {
	if(sinc_table_ready) return;
	for(int phase = 0; phase <= SINC_PHASES; phase++) {
		float *const row = &SINC_TABLE[phase * SINC_TAPS];
		double sum = 0;
		for(int k = 0; k < SINC_TAPS; k++) {
			const double t = k - SINC_NEWER - (double)phase / SINC_PHASES;
			const double sinc = t == 0 ? 1 : sin(M_PI * t) / (M_PI * t);
			const float v = (float)(sinc * ss_gs_kaiser(t / (SINC_TAPS / 2.0), 8.0));
			row[k] = v;
			sum += v;
		}
		for(int k = 0; k < SINC_TAPS; k++) row[k] = (float)(row[k] / sum);
	}
	sinc_table_ready = true;
}

void ss_gs_delay_init(SS_GSDelay *d, unsigned maxDelay) {
	unsigned size = 2;
	/* Room for the band-limited read's older taps: SINC_TAPS - SINC_NEWER + 2. */
	while(size < maxDelay + 11) size *= 2;
	ss_gs_sinc_table_init();
	d->buf = (float *)calloc(size, sizeof(float));
	d->mask = size - 1;
	d->pos = 0;
}
void ss_gs_delay_free(SS_GSDelay *d) { free(d->buf); d->buf = NULL; }
void ss_gs_delay_write(SS_GSDelay *d, float x) {
	d->pos = (d->pos + 1) & d->mask;
	d->buf[d->pos] = x;
}
float ss_gs_delay_read(const SS_GSDelay *d, unsigned delay) {
	return d->buf[(d->pos - delay) & d->mask];
}
float ss_gs_delay_read_linear(const SS_GSDelay *d, double delay) {
	const unsigned whole = (unsigned)floor(delay);
	const float a = d->buf[(d->pos - whole) & d->mask];
	const float b = d->buf[(d->pos - whole - 1) & d->mask];
	return (float)(a + (b - a) * (delay - whole));
}
float ss_gs_delay_read_sinc(const SS_GSDelay *d, double delay) {
	const double whole = floor(delay);
	const double fraction = delay - whole;
	/* A negative delay goes to the Lagrange read below (the newest sample)
	 * rather than through an unsigned index. */
	if(fraction == 0 && whole >= 0) return d->buf[(d->pos - (unsigned)whole) & d->mask];
	if(whole < SINC_NEWER) return ss_gs_delay_read_lagrange(d, delay);
	const unsigned row = (unsigned)lround(fraction * SINC_PHASES) * SINC_TAPS;
	const unsigned newest = d->pos - (unsigned)whole + SINC_NEWER;
	double y = 0;
	for(int k = 0; k < SINC_TAPS; k++) y += SINC_TABLE[row + k] * d->buf[(newest - k) & d->mask];
	return (float)y;
}
float ss_gs_delay_read_lagrange(const SS_GSDelay *d, double delay) {
	/* Extrapolating past the newest sample made the 3D loops unstable below
	 * 22.05 kHz. */
	if(delay <= 0) return d->buf[d->pos & d->mask];
	const unsigned whole = (unsigned)floor(delay);
	const double m = delay - whole;
	if(m == 0) return d->buf[(d->pos - whole) & d->mask];
	/* The points sit at whole - 1 to whole + 2, moved back until the first one
	 * is the newest sample. */
	const unsigned first = whole > 1 ? whole - 1 : 0;
	const double t = delay - first;
	const unsigned p = d->pos - first;
	const double x0 = d->buf[p & d->mask];
	const double x1 = d->buf[(p - 1) & d->mask];
	const double x2 = d->buf[(p - 2) & d->mask];
	const double x3 = d->buf[(p - 3) & d->mask];
	return (float)((-x0 * (t - 1) * (t - 2) * (t - 3)) / 6 +
		(x1 * t * (t - 2) * (t - 3)) / 2 -
		(x2 * t * (t - 1) * (t - 3)) / 2 +
		(x3 * t * (t - 1) * (t - 2)) / 6);
}
float ss_gs_delay_read_grid(const SS_GSDelay *d, double delay, double step, int offset) {
	const double whole = floor(delay);
	const double fraction = delay - whole;
	const float a = ss_gs_delay_read_sinc(d, fmax(0, whole * step - offset));
	if(fraction == 0) return a;
	const float b = ss_gs_delay_read_sinc(d, fmax(0, (whole + 1) * step - offset));
	return (float)(a + (b - a) * fraction);
}
void ss_gs_delay_clear(SS_GSDelay *d) {
	if(d->buf) memset(d->buf, 0, (size_t)(d->mask + 1) * sizeof(float));
}
