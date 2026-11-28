/*
 * delay_line.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/delay_line.ts.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "delay_line.h"

void ss_gs_delay_init(SS_GSDelay *d, unsigned maxDelay) {
	unsigned size = 2;
	while(size < maxDelay + 11) size *= 2;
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
void ss_gs_delay_clear(SS_GSDelay *d) {
	if(d->buf) memset(d->buf, 0, (size_t)(d->mask + 1) * sizeof(float));
}
