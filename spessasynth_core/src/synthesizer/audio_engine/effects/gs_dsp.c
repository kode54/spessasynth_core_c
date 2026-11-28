/*
 * gs_dsp.c
 * Shared DSP blocks for the Sound Canvas GS effects. Port of upstream
 * effects/gs/implementation/dsp/blocks/{delay_line,first_order_filter,
 * send_input,lfo}.ts (the whole/linear reads and one-poles the system
 * effects use; the band-limited sinc read is not needed here).
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "gs_dsp.h"

#define DC_BLOCKER_HZ 19.88
#define FLUSH 1e-30

/* ── Delay line ──────────────────────────────────────────────────────────── */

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

/* ── First order section ─────────────────────────────────────────────────── */

void ss_gs_fo_init(SS_GSFirstOrder *f, double sr) {
	f->b0 = 1; f->b1 = 0; f->a1 = 0; f->x1 = 0; f->y1 = 0; f->sr = sr;
}
void ss_gs_fo_set(SS_GSFirstOrder *f, double b0, double b1, double a1) {
	f->b0 = b0; f->b1 = b1; f->a1 = a1;
}
void ss_gs_fo_off(SS_GSFirstOrder *f) { ss_gs_fo_set(f, 1, 0, 0); }
static double prewarp(double freq, double sr) {
	return tan(M_PI * fmin(freq, sr * 0.49) / sr);
}
void ss_gs_fo_highpass(SS_GSFirstOrder *f, double freq) {
	ss_gs_fo_highpass_gain(f, freq, 1.0);
}
void ss_gs_fo_highpass_gain(SS_GSFirstOrder *f, double freq, double gain) {
	const double t = prewarp(freq, f->sr);
	const double b = gain / (1 + t);
	ss_gs_fo_set(f, b, -b, (1 - t) / (1 + t));
}
void ss_gs_fo_lowpass(SS_GSFirstOrder *f, double freq, double gain) {
	const double t = prewarp(freq, f->sr);
	const double b = (gain * t) / (1 + t);
	ss_gs_fo_set(f, b, b, (1 - t) / (1 + t));
}
void ss_gs_fo_damp_pole(SS_GSFirstOrder *f, double pole) {
	const double scale = SS_GS_HARDWARE_RATE / f->sr;
	const double gain = (1 - pole) / (1 + pole);
	const double k = gain, zero = scale, p = gain * scale;
	ss_gs_fo_set(f, (k * (1 + zero)) / (1 + p), (k * (zero - 1)) / (1 + p), (1 - p) / (1 + p));
}
void ss_gs_fo_analog(SS_GSFirstOrder *f, double gain, double scale, double product) {
	ss_gs_fo_set(f, (gain * (1 + scale)) / (1 + product),
		(gain * (scale - 1)) / (1 + product), (1 - product) / (1 + product));
}
void ss_gs_fo_pole_zero(SS_GSFirstOrder *f, double zeroHz, double poleHz, double k) {
	ss_gs_fo_analog(f, k, prewarp(zeroHz, f->sr), prewarp(poleHz, f->sr));
}
void ss_gs_fo_low_shelf(SS_GSFirstOrder *f, double freq, double gainDb) {
	const double w = prewarp(freq, f->sr);
	const double g = pow(10.0, gainDb / 20.0);
	if(g >= 1) ss_gs_fo_analog(f, 1, w, w / g);
	else ss_gs_fo_analog(f, 1, w * g, w);
}
void ss_gs_fo_high_shelf(SS_GSFirstOrder *f, double freq, double gainDb) {
	const double w = prewarp(freq, f->sr);
	const double g = pow(10.0, gainDb / 20.0);
	if(g >= 1) ss_gs_fo_analog(f, g, w, w * g);
	else ss_gs_fo_analog(f, g, w / g, w);
}
float ss_gs_fo_process(SS_GSFirstOrder *f, float x) {
	double y = f->b0 * x + f->b1 * f->x1 + f->a1 * f->y1;
	if(fabs(y) < FLUSH) y = 0;
	f->x1 = x; f->y1 = y;
	return (float)y;
}
void ss_gs_fo_clear(SS_GSFirstOrder *f) { f->x1 = 0; f->y1 = 0; }

/* ── Send input ──────────────────────────────────────────────────────────── */

void ss_gs_send_init(SS_GSSend *s, double sr) {
	ss_gs_fo_init(&s->dc, sr);
	ss_gs_fo_highpass(&s->dc, DC_BLOCKER_HZ);
	ss_gs_fo_init(&s->lp, sr);
	ss_gs_fo_off(&s->lp);
}
void ss_gs_send_pre_lp(SS_GSSend *s, int value) {
	if(value <= 0) ss_gs_fo_off(&s->lp);
	else ss_gs_fo_damp_pole(&s->lp, (double)(value < 7 ? value : 7) / 8.0);
}
float ss_gs_send_process(SS_GSSend *s, float x) {
	return ss_gs_fo_process(&s->lp, ss_gs_fo_process(&s->dc, x));
}
void ss_gs_send_clear(SS_GSSend *s) { ss_gs_fo_clear(&s->dc); ss_gs_fo_clear(&s->lp); }

/* ── LFO ─────────────────────────────────────────────────────────────────── */

void ss_gs_lfo_init(SS_GSLfo *l, double sr) {
	l->phase = 0; l->increment = 0; l->sr = sr;
}
void ss_gs_lfo_set_rate(SS_GSLfo *l, double hz) {
	l->increment = (2 * hz) / l->sr;
}
double ss_gs_lfo_process(SS_GSLfo *l) {
	double phase = l->phase + l->increment;
	if(phase >= 1) phase -= 2;
	l->phase = phase;
	return phase;
}
void ss_gs_lfo_clear(SS_GSLfo *l) { l->phase = 0; }