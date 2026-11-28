/*
 * efx_dsp.c
 * Shared DSP for the GS insertion (EFX) types. Port of upstream
 * effects/gs/implementation/dsp/{glue,peaking_table}.ts and
 * blocks/{biquad,peaking_band}.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "efx_dsp.h"
#include "peaking_table.h"
#include "conversion_table.h"

#define FLUSH 1e-30

static double prewarp(double freq, double sr) {
	return tan(M_PI * fmin(freq, sr * 0.49) / sr);
}

/* ── Biquad ──────────────────────────────────────────────────────────────── */

void ss_efx_biquad_init(SS_EFXBiquad *b, double sr) {
	b->b0 = 1; b->b1 = 0; b->b2 = 0; b->a1 = 0; b->a2 = 0;
	b->s1 = 0; b->s2 = 0; b->sr = sr;
}
void ss_efx_biquad_off(SS_EFXBiquad *b) {
	b->b0 = 1; b->b1 = b->b2 = b->a1 = b->a2 = 0;
}
void ss_efx_biquad_analog(SS_EFXBiquad *b, double n2, double n1, double n0,
                          double d2, double d1, double d0) {
	const double a0 = d2 + d1 + d0;
	b->b0 = (n2 + n1 + n0) / a0;
	b->b1 = (2 * (n0 - n2)) / a0;
	b->b2 = (n2 - n1 + n0) / a0;
	b->a1 = (2 * (d0 - d2)) / a0;
	b->a2 = (d2 - d1 + d0) / a0;
}
void ss_efx_biquad_pole_zero(SS_EFXBiquad *b, double pole, double poleQ,
                             double zero, double zeroQ) {
	const double wp = prewarp(pole, b->sr);
	const double wz = prewarp(zero, b->sr);
	ss_efx_biquad_analog(b, 1, wz / zeroQ, wz * wz, 1, wp / poleQ, wp * wp);
}
void ss_efx_biquad_peaking(SS_EFXBiquad *b, double freq, double q, double gainDb) {
	const double g = pow(10.0, gainDb / 20.0);
	/* A cut is the exact inverse of the boost; Q belongs to the boost side. */
	if(g >= 1) ss_efx_biquad_pole_zero(b, freq, q, freq, q / g);
	else ss_efx_biquad_pole_zero(b, freq, g * q, freq, q);
}
double ss_efx_biquad_process(SS_EFXBiquad *b, double x) {
	const double y = b->b0 * x + b->s1;
	double s1 = b->b1 * x - b->a1 * y + b->s2;
	double s2 = b->b2 * x - b->a2 * y;
	if(fabs(s1) < FLUSH) s1 = 0;
	if(fabs(s2) < FLUSH) s2 = 0;
	b->s1 = s1; b->s2 = s2;
	return y;
}
void ss_efx_biquad_clear(SS_EFXBiquad *b) { b->s1 = 0; b->s2 = 0; }

/* ── Peaking band ────────────────────────────────────────────────────────── */

void ss_efx_peaking_init(SS_EFXPeaking *p, double sr) {
	ss_efx_biquad_init(&p->biquad, sr);
}
void ss_efx_peaking_set(SS_EFXPeaking *p, double freq, double lowerEdge, double gainDb) {
	const double t = prewarp(freq, p->biquad.sr);
	const double edge = prewarp(lowerEdge, p->biquad.sr);
	ss_efx_biquad_peaking(&p->biquad, freq, t / ((t * t) / edge - edge), gainDb);
}
void ss_efx_peaking_entry(SS_EFXPeaking *p, int table, int q, int gain) {
	const int e = ((table * 5 + q) * 25 + gain) * 3;
	ss_efx_peaking_set(p, PEAKING_TABLE[e], PEAKING_TABLE[e + 1], PEAKING_TABLE[e + 2]);
}
void ss_efx_peaking_parameters(SS_EFXPeaking *p, int frequency, int q, int gain) {
	ss_efx_peaking_entry(p, frequency >> 3, q, ss_efx_peaking_gain(gain));
}
double ss_efx_peaking_process(SS_EFXPeaking *p, double x) {
	return ss_efx_biquad_process(&p->biquad, x);
}
void ss_efx_peaking_clear(SS_EFXPeaking *p) { ss_efx_biquad_clear(&p->biquad); }

/* ── Gain laws ───────────────────────────────────────────────────────────── */

/* Level (0-127) to the gain byte (close to (v/127)^1.25 but a table). */
static const uint8_t LEVEL_TABLE[128] = {
	0x00, 0x01, 0x01, 0x02, 0x03, 0x04, 0x04, 0x05, 0x06, 0x06, 0x07, 0x08,
	0x09, 0x09, 0x0a, 0x0b, 0x0c, 0x0c, 0x0d, 0x0e, 0x0f, 0x0f, 0x10, 0x11,
	0x12, 0x13, 0x13, 0x14, 0x15, 0x16, 0x17, 0x17, 0x18, 0x19, 0x1a, 0x1b,
	0x1c, 0x1c, 0x1d, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x22, 0x23, 0x24, 0x25,
	0x26, 0x27, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2c, 0x2d, 0x2e, 0x2f, 0x30,
	0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3c,
	0x3d, 0x3e, 0x3f, 0x40, 0x41, 0x42, 0x43, 0x44, 0x46, 0x47, 0x48, 0x49,
	0x4a, 0x4b, 0x4c, 0x4d, 0x4e, 0x4f, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56,
	0x57, 0x59, 0x5a, 0x5b, 0x5c, 0x5d, 0x5f, 0x60, 0x61, 0x62, 0x63, 0x65,
	0x66, 0x67, 0x68, 0x6a, 0x6b, 0x6c, 0x6e, 0x6f, 0x70, 0x72, 0x73, 0x74,
	0x75, 0x77, 0x78, 0x7a, 0x7b, 0x7c, 0x7e, 0x7f
};

double ss_efx_level_gain(int level) {
	if(level < 0) level = 0;
	if(level > 127) level = 127;
	return (double)LEVEL_TABLE[level] / 128.0;
}
double ss_efx_shelf_gain(int value) {
	int dB = value - 64;
	if(dB < -12) dB = -12;
	if(dB > 12) dB = 12;
	return (double)dB;
}
int ss_efx_peaking_gain(int value) {
	int g = value - 0x34;
	if(g < 0) g = 0;
	if(g > 24) g = 24;
	return g;
}

/* ── Conversion table ────────────────────────────────────────────────────── */

double ss_efx_conversion(int value, int column) {
	if(value < 0) value = 0;
	if(value > 127) value = 127;
	return CONVERSION_TABLE[value][column];
}
double ss_efx_lfo_rate(double hz) {
	/* Quantize to the hardware's phase increment step. */
	return (2.0 * floor((hz * 16777216.0) / 16000.0 / 2.0) * 16000.0) / 16777216.0;
}
double ss_efx_rate1(int value) {
	return ss_efx_lfo_rate(ss_efx_conversion(value, SS_EFX_COL_RATE1));
}
double ss_efx_rate2(int value) {
	return ss_efx_lfo_rate(ss_efx_conversion(value, SS_EFX_COL_RATE2));
}

/* ── Tremolo / auto pan ──────────────────────────────────────────────────── */

#define TREMOLO_SMOOTHER_HZ 50.0

static double tremolo_rest(double depth) {
	return floor((127.0 - round(128.0 * depth)) / 2.0) / 64.0;
}
static double parabolic_sine(double phase) {
	return 4.0 * phase * (1.0 - fabs(phase));
}

void ss_efx_tremolo_init(SS_EFXTremolo *t, double sr) {
	ss_gs_lfo_init(&t->lfo, sr);
	t->smoothing = 1.0 - exp((-2.0 * M_PI * TREMOLO_SMOOTHER_HZ) / sr);
	t->pan = false;
	t->wave = 0;
	t->depth = 0;
	t->rest = 1;
	t->smoothed = 0;
	t->left = 1;
	t->right = 1;
}
void ss_efx_tremolo_set_pan(SS_EFXTremolo *t, bool pan) { t->pan = pan; }
void ss_efx_tremolo_set_wave(SS_EFXTremolo *t, int wave) { t->wave = wave; }
void ss_efx_tremolo_set_rate(SS_EFXTremolo *t, double hz) { ss_gs_lfo_set_rate(&t->lfo, hz); }
void ss_efx_tremolo_set_depth(SS_EFXTremolo *t, double depth) {
	t->depth = depth;
	t->rest = tremolo_rest(depth);
}
void ss_efx_tremolo_process(SS_EFXTremolo *t) {
	const double phase = ss_gs_lfo_process(&t->lfo);
	double w;
	switch(t->wave) {
		case 0: w = 2.0 * fabs(phase) - 1.0; break;   /* triangle */
		case 1: w = phase >= 0 ? 1.0 : -1.0; break;    /* square */
		case 2: w = parabolic_sine(phase); break;      /* sine */
		case 3: w = phase; break;                      /* saw up */
		default: w = -phase; break;                    /* saw down */
	}
	t->smoothed += t->smoothing * (w - t->smoothed);
	const double up = 0.5 + 0.5 * t->smoothed;
	t->left = t->depth * up + t->rest;
	t->right = t->pan ? t->depth * (1.0 - up) + t->rest : t->left;
}
void ss_efx_tremolo_clear(SS_EFXTremolo *t) {
	ss_gs_lfo_clear(&t->lfo);
	t->smoothed = 0;
}

/* ── More conversions ────────────────────────────────────────────────────── */

double ss_efx_modulation_depth(int value) {
	return (25395.0 * (exp(0.00546 * value) - 1.0)) / 2048.0;
}

static const uint8_t RESONANCES[128] = {
	0, 1, 1, 2, 3, 3, 4, 4, 5, 6, 6, 7, 8, 8, 9, 10, 10, 11, 12, 12, 13, 14, 15, 15, 16, 17, 17, 18, 19, 20, 20, 21,
	22, 22, 23, 24, 25, 26, 26, 27, 28, 29, 29, 30, 31, 32, 33, 33, 34, 35, 36, 37, 37, 38, 39, 40, 41, 42, 42, 43,
	44, 45, 46, 47, 48, 49, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69,
	70, 71, 72, 73, 74, 75, 76, 77, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 92, 93, 94, 95, 96, 97, 98, 100,
	101, 102, 103, 104, 105, 107, 108, 109, 110, 112, 113, 114
};
double ss_efx_resonance_gain(int value) {
	if(value < 0) value = 0;
	if(value > 127) value = 127;
	return (double)RESONANCES[value] / 128.0;
}

/* ── Phaser ──────────────────────────────────────────────────────────────── */

/* The all-pass pole at 32 kHz per Manual value, over 8192 (x 0.45). */
static const int16_t MANUAL_POLES[128] = {
	14842, 14696, 14551, 14407, 14265, 14124, 13985, 13846, 13709, 13573, 13439, 13305, 13173, 13042,
	12912, 12783, 12656, 12529, 12404, 12279, 12156, 11912, 11673, 11438, 11206, 10978, 10754, 10534,
	10317, 10103, 9893, 9686, 9483, 9282, 9084, 8890, 8698, 8509, 8323, 8140, 7959, 7781, 7606, 7433, 7262, 7094,
	6928, 6764, 6603, 6444, 6286, 6131, 5978, 5828, 5679, 5532, 4824, 4159, 3534, 2943, 2386, 1858, 1357, 882, 430,
	0, -410, -802, -1177, -1536, -1880, -2210, -2526, -2831, -3124, -3406, -3678, -3941, -4194, -4439, -4676, -4905,
	-5127, -5342, -5550, -5753, -5949, -6140, -6326, -6506, -6682, -6853, -7020, -7183, -7341, -7496, -7647, -7795,
	-7939, -8080, -8218, -8353, -8486, -8615, -8742, -8866, -8988, -9108, -9225, -9340, -9453, -9564, -9674, -9781,
	-9887, -9990, -10093, -10193, -10292, -10390, -10486, -10581, -10674, -10766, -10857, -10947,
	-10947, -10947
};
/* How far the LFO may raise the pole per Manual value, over 128. */
static const uint8_t MANUAL_SWEEPS[59] = {
	16, 17, 19, 20, 22, 23, 25, 26, 28, 29, 30, 32, 33, 34, 36, 37, 38, 40, 41, 42, 44, 47, 49, 51, 53, 55, 57, 60,
	62, 64, 66, 69, 71, 73, 75, 77, 79, 81, 83, 85, 87, 89, 91, 92, 94, 96, 97, 99, 101, 102, 103, 104, 106, 107,
	108, 110, 118, 123, 127
};

void ss_efx_phaser_init(SS_EFXPhaser *p, double sr) {
	ss_gs_lfo_init(&p->lfo, sr);
	p->scale = SS_GS_HARDWARE_RATE / sr;
	const double delay = fmax(1.0, sr / SS_GS_HARDWARE_RATE);
	p->feedback_delay = (int)floor(delay);
	p->feedback_fraction = delay - p->feedback_delay;
	p->history_length = p->feedback_delay + 1;
	p->history = (double *)calloc(SS_EFX_PHASER_CHANNELS * p->history_length, sizeof(double));
	for(int c = 0; c < SS_EFX_PHASER_CHANNELS; c++) {
		ss_gs_fo_init(&p->dc[c], sr);
		ss_gs_fo_highpass(&p->dc[c], 19.88);
	}
	memset(p->states, 0, sizeof(p->states));
	p->coefficient = 0; p->manual = 0; p->sweep = 0; p->depth = 0; p->resonance = 0;
}
void ss_efx_phaser_free(SS_EFXPhaser *p) { free(p->history); p->history = NULL; }
void ss_efx_phaser_set_manual(SS_EFXPhaser *p, int value) {
	if(value < 0) value = 0;
	if(value > 127) value = 127;
	p->manual = (0.45 * MANUAL_POLES[value]) / 8192.0;
	p->sweep = (0.9 * MANUAL_SWEEPS[value < 58 ? value : 58]) / 128.0;
}
void ss_efx_phaser_set_rate(SS_EFXPhaser *p, double hz) { ss_gs_lfo_set_rate(&p->lfo, hz); }
void ss_efx_phaser_set_depth(SS_EFXPhaser *p, double depth) { p->depth = depth; }
void ss_efx_phaser_set_resonance(SS_EFXPhaser *p, int value) { p->resonance = ss_efx_resonance_gain(value); }
void ss_efx_phaser_step(SS_EFXPhaser *p) {
	const double pole = p->manual + p->sweep * p->depth * fabs(ss_gs_lfo_process(&p->lfo));
	const double t = ((1.0 - pole) / (1.0 + pole)) * p->scale;
	p->coefficient = (t - 1.0) / (t + 1.0);
}
double ss_efx_phaser_process(SS_EFXPhaser *p, int channel, double x) {
	const int h = channel * p->history_length;
	const double newer = p->history[h + p->feedback_delay - 1];
	const double feedback = newer + (p->history[h + p->feedback_delay] - newer) * p->feedback_fraction;
	double y = ss_gs_fo_process(&p->dc[channel], (float)(x + p->resonance * feedback));
	const double a = p->coefficient;
	const int end = (channel + 1) * SS_EFX_PHASER_SECTIONS;
	for(int i = channel * SS_EFX_PHASER_SECTIONS; i < end; i++) {
		const double out = a * y + p->states[i];
		p->states[i] = y - a * out;
		y = out;
	}
	for(int i = h + p->history_length - 1; i > h; i--)
		p->history[i] = p->history[i - 1];
	p->history[h] = y;
	return y;
}
void ss_efx_phaser_clear(SS_EFXPhaser *p) {
	ss_gs_lfo_clear(&p->lfo);
	memset(p->states, 0, sizeof(p->states));
	memset(p->history, 0, (size_t)(SS_EFX_PHASER_CHANNELS * p->history_length) * sizeof(double));
	for(int c = 0; c < SS_EFX_PHASER_CHANNELS; c++) ss_gs_fo_clear(&p->dc[c]);
}

/* ── Pan table ───────────────────────────────────────────────────────────── */

static const uint8_t PAN_TABLE[128] = {
	0x7f, 0x7f, 0x7e, 0x7e, 0x7d, 0x7d, 0x7d, 0x7c, 0x7c, 0x7b, 0x7b, 0x7b,
	0x7a, 0x7a, 0x79, 0x79, 0x78, 0x78, 0x77, 0x77, 0x77, 0x76, 0x76, 0x75,
	0x75, 0x74, 0x74, 0x73, 0x73, 0x72, 0x72, 0x71, 0x71, 0x70, 0x70, 0x6f,
	0x6f, 0x6e, 0x6e, 0x6d, 0x6d, 0x6c, 0x6c, 0x6b, 0x6a, 0x6a, 0x69, 0x69,
	0x68, 0x67, 0x67, 0x66, 0x66, 0x65, 0x64, 0x64, 0x63, 0x62, 0x62, 0x61,
	0x60, 0x60, 0x5f, 0x5e, 0x5e, 0x5d, 0x5c, 0x5b, 0x5b, 0x5a, 0x59, 0x58,
	0x58, 0x57, 0x56, 0x55, 0x54, 0x53, 0x53, 0x52, 0x51, 0x50, 0x4f, 0x4e,
	0x4d, 0x4c, 0x4b, 0x4a, 0x49, 0x48, 0x47, 0x46, 0x45, 0x44, 0x42, 0x41,
	0x40, 0x3f, 0x3e, 0x3c, 0x3b, 0x3a, 0x38, 0x37, 0x35, 0x34, 0x32, 0x31,
	0x2f, 0x2d, 0x2c, 0x2a, 0x28, 0x26, 0x24, 0x22, 0x20, 0x1e, 0x1b, 0x19,
	0x16, 0x14, 0x11, 0x0e, 0x0b, 0x07, 0x04, 0x00
};
double ss_efx_pan_left(int pan) {
	if(pan < 0) pan = 0; if(pan > 127) pan = 127;
	return (double)PAN_TABLE[pan] / 128.0;
}
double ss_efx_pan_right(int pan) {
	if(pan < 0) pan = 0; if(pan > 127) pan = 127;
	return (double)PAN_TABLE[127 - pan] / 128.0;
}

/* ── Output lag (whole 32 kHz samples, Thiran allpass for the fraction) ──── */

void ss_efx_lag_init(SS_EFXOutputLag *l, double sr, int samples) {
	const double delay = (samples * sr) / SS_GS_HARDWARE_RATE;
	l->whole = (int)round(delay);
	l->a = NULL; l->inputs = NULL; l->outputs = NULL; l->order = 0;
	if(fabs(delay - l->whole) < 1e-9) {
		l->use_line = true;
		ss_gs_delay_init(&l->line, l->whole);
	} else {
		l->use_line = false;
		const int order = (int)floor(delay) + 1;
		l->order = order;
		l->a = (double *)calloc(order, sizeof(double));
		l->inputs = (double *)calloc(order + 1, sizeof(double));
		l->outputs = (double *)calloc(order, sizeof(double));
		double binomial = 1;
		for(int k = 1; k <= order; k++) {
			binomial = (binomial * (order - k + 1)) / k;
			double p = 1;
			for(int n = 0; n <= order; n++)
				p *= (delay - order + n) / (delay - order + k + n);
			l->a[k - 1] = (k % 2 == 0 ? 1 : -1) * binomial * p;
		}
	}
}
void ss_efx_lag_free(SS_EFXOutputLag *l) {
	if(l->use_line) ss_gs_delay_free(&l->line);
	free(l->a); free(l->inputs); free(l->outputs);
	l->a = l->inputs = l->outputs = NULL;
}
double ss_efx_lag_process(SS_EFXOutputLag *l, double x) {
	if(l->use_line) {
		ss_gs_delay_write(&l->line, (float)x);
		return ss_gs_delay_read(&l->line, l->whole);
	}
	const int order = l->order;
	for(int k = order; k > 0; k--) l->inputs[k] = l->inputs[k - 1];
	l->inputs[0] = x;
	double y = l->inputs[order];
	for(int k = 1; k <= order; k++)
		y += l->a[k - 1] * (l->inputs[order - k] - l->outputs[k - 1]);
	if(fabs(y) < FLUSH) y = 0;
	for(int k = order - 1; k > 0; k--) l->outputs[k] = l->outputs[k - 1];
	l->outputs[0] = y;
	return y;
}
void ss_efx_lag_clear(SS_EFXOutputLag *l) {
	if(l->use_line) ss_gs_delay_clear(&l->line);
	if(l->inputs) memset(l->inputs, 0, (size_t)(l->order + 1) * sizeof(double));
	if(l->outputs) memset(l->outputs, 0, (size_t)l->order * sizeof(double));
}

/* ── Mono mix / pan ──────────────────────────────────────────────────────── */

void ss_efx_mono_mix_init(SS_EFXMonoMix *m, double sr) {
	ss_efx_lag_init(&m->left, sr, 1);
	m->skewed_left = 0; m->skewed_right = 0;
}
void ss_efx_mono_mix_free(SS_EFXMonoMix *m) { ss_efx_lag_free(&m->left); }
double ss_efx_mono_mix_process(SS_EFXMonoMix *m, double left, double right) {
	const double delayed = ss_efx_lag_process(&m->left, left);
	m->skewed_left = delayed;
	m->skewed_right = right;
	return 0.5 * (delayed + right);
}
void ss_efx_mono_mix_clear(SS_EFXMonoMix *m) { ss_efx_lag_clear(&m->left); }

void ss_efx_mono_pan_init(SS_EFXMonoPan *p, double sr) {
	ss_efx_lag_init(&p->lag, sr, 1);
	p->left = 0; p->right = 0; p->gain_l = 0; p->gain_r = 0;
}
void ss_efx_mono_pan_free(SS_EFXMonoPan *p) { ss_efx_lag_free(&p->lag); }
void ss_efx_mono_pan_set(SS_EFXMonoPan *p, int pan, double gain) {
	p->gain_l = ss_efx_pan_left(pan) * gain;
	p->gain_r = ss_efx_pan_right(pan) * gain;
}
void ss_efx_mono_pan_process(SS_EFXMonoPan *p, double x) {
	p->left = x * p->gain_l;
	p->right = ss_efx_lag_process(&p->lag, x * p->gain_r);
}
void ss_efx_mono_pan_clear(SS_EFXMonoPan *p) { ss_efx_lag_clear(&p->lag); }

/* ── Wah ─────────────────────────────────────────────────────────────────── */

#define WAH_ATTACK 1.03662109375
#define WAH_ATTACK_SEED 0.0000002384185791015625 /* 2^-22 */
#define WAH_RELEASE (1.0 - 1.0 / 2048.0)
#define WAH_SMOOTHER (255.0 / 256.0)

static double wah_side_chain_hz(void) {
	return (SS_GS_HARDWARE_RATE / M_PI) * atan((1 - 53.0 / 128) / (1 + 53.0 / 128));
}
static double wah_side_chain_gain(void) {
	return (2.0 * 91) / 128 / (1 + 53.0 / 128);
}

void ss_efx_wah_init(SS_EFXWah *w, double sr) {
	ss_efx_biquad_init(&w->filter, sr);
	ss_gs_lfo_init(&w->lfo, sr);
	ss_gs_fo_init(&w->side1, sr);
	ss_gs_fo_highpass_gain(&w->side1, wah_side_chain_hz(), wah_side_chain_gain());
	ss_gs_fo_init(&w->side2, sr);
	ss_gs_fo_highpass_gain(&w->side2, wah_side_chain_hz(), wah_side_chain_gain());
	w->scale = SS_GS_HARDWARE_RATE / sr;
	w->attack = pow(WAH_ATTACK, w->scale);
	w->attack_seed = (WAH_ATTACK_SEED * (w->attack - 1)) / (WAH_ATTACK - 1);
	w->release = pow(WAH_RELEASE, w->scale);
	w->smoothing = 1 - pow(WAH_SMOOTHER, w->scale);
	w->band_pass = false; w->up = true; w->envelope_on = true;
	w->peak = 0; w->peak_value = 0; w->manual = 0; w->sensitivity = 0; w->depth = 0;
	w->envelope = 0; w->coefficient = 0; w->last_coefficient = -1; w->last_damping = -1;
}
static void wah_update_peak(SS_EFXWah *w) {
	w->peak = w->band_pass ? 4.0 * pow(40.0, -w->peak_value / 127.0)
	                       : pow(25.0, -w->peak_value / 127.0);
	w->last_coefficient = -1;
}
void ss_efx_wah_set_filter_type(SS_EFXWah *w, bool bp) { w->band_pass = bp; wah_update_peak(w); }
void ss_efx_wah_set_peak(SS_EFXWah *w, int value) { w->peak_value = value; wah_update_peak(w); }
void ss_efx_wah_set_manual(SS_EFXWah *w, double m) { w->manual = m; }
void ss_efx_wah_set_sensitivity(SS_EFXWah *w, double s) { w->sensitivity = 4 * s; }
void ss_efx_wah_set_rate(SS_EFXWah *w, double hz) { ss_gs_lfo_set_rate(&w->lfo, hz); }
void ss_efx_wah_set_depth(SS_EFXWah *w, double d) { w->depth = d; }
void ss_efx_wah_set_polarity(SS_EFXWah *w, bool up) { w->up = up; }
void ss_efx_wah_set_envelope(SS_EFXWah *w, bool on) { w->envelope_on = on; }

static void wah_design(SS_EFXWah *w, double f, double s1) {
	w->last_coefficient = f;
	w->last_damping = s1;
	const double sr = w->filter.sr;
	const double fd = f * s1 * (w->band_pass ? 1 : w->peak);
	const double s2 = 4 - 2 * fd - f * f;
	const double w32 = f / sqrt(s2);
	if(w->band_pass) {
		const double width = (2 * fd) / s2;
		double low = sqrt(w32 * w32 + 0.25 * width * width) - 0.5 * width;
		double high = low + width;
		if(w->scale != 1) {
			low = prewarp((SS_GS_HARDWARE_RATE / M_PI) * atan(low), sr);
			high = prewarp((SS_GS_HARDWARE_RATE / M_PI) * atan(high), sr);
		}
		const double band = high - low;
		ss_efx_biquad_analog(&w->filter, 0, (127.0 / 64) * band, 0, 1, band, low * high);
	} else {
		const double l = w->scale == 1 ? 1
			: w32 / prewarp((SS_GS_HARDWARE_RATE / M_PI) * atan(w32), sr);
		const double n = (127.0 / 128) * 0.5 * f * f;
		ss_efx_biquad_analog(&w->filter, 0, n * l, n, s2 * l * l, 2 * fd * l, f * f);
	}
}

double ss_efx_wah_process(SS_EFXWah *w, double x) {
	double y = 0;
	if(w->envelope_on) {
		const double v = fabs(ss_gs_fo_process(&w->side2,
			ss_gs_fo_process(&w->side1, (float)x)) * (127.0 / 32) * w->sensitivity);
		double e = w->envelope;
		e = v >= 0.1 * e ? e * w->attack + w->attack_seed : e * w->release;
		if(e > 1) e = 1;
		w->envelope = e;
		y = e < 0.1 ? 4.9609375 * e : 0.5555419921875 * e + 0.4444580078125;
	}
	const double swing = w->depth * fabs(ss_gs_lfo_process(&w->lfo)) + y;
	double cw = w->up ? w->manual - 0.1 + (127.0 / 128) * swing
	                  : w->manual + 0.1 - swing;
	if(cw < 0) cw = 0; if(cw > 1) cw = 1;
	const double target = M_PI * ((127.0 / 128) * cw < 0.5
		? (3 * cw) / 32 + 1.0 / 64
		: (3 * cw) / 8 - 1.0 / 8);
	w->coefficient += w->smoothing * (target - w->coefficient);
	const double f = w->coefficient;
	double s1 = w->band_pass ? w->peak * fmax(0.1, fmin(0.4, f)) : 1;
	s1 = fmin(s1, fmin(1.95, 2 - f));
	if(f != w->last_coefficient || s1 != w->last_damping)
		wah_design(w, f, s1);
	return ss_efx_biquad_process(&w->filter, x);
}
void ss_efx_wah_clear(SS_EFXWah *w) {
	ss_efx_biquad_clear(&w->filter);
	ss_gs_lfo_clear(&w->lfo);
	ss_gs_fo_clear(&w->side1); ss_gs_fo_clear(&w->side2);
	w->envelope = 0; w->coefficient = 0; w->last_coefficient = -1;
}

/* ── Oversampler ─────────────────────────────────────────────────────────── */

static double bessel_i0(double x) {
	double sum = 1, term = 1;
	for(int k = 1; k < 32; k++) {
		term *= (x / (2.0 * k)) * (x / (2.0 * k));
		sum += term;
	}
	return sum;
}
static double kaiser_win(double t, double beta) {
	return bessel_i0(beta * sqrt(1 - t * t)) / bessel_i0(beta);
}

void ss_efx_oversampler_init(SS_EFXOversampler *o) {
	const double beta = 8.0;
	for(int i = 0; i < SS_EFX_OS_TAPS; i++) {
		const double t = (i - (SS_EFX_OS_TAPS - 1) / 2.0) / 2.0;
		const double sinc = t == 0 ? 1 : sin(M_PI * t) / (M_PI * t);
		o->taps[i] = 0.5 * sinc * kaiser_win((i - (SS_EFX_OS_TAPS - 1) / 2.0) /
			((SS_EFX_OS_TAPS - 1) / 2.0), beta);
	}
	ss_efx_oversampler_clear(o);
	o->first = 0; o->second = 0;
}
void ss_efx_oversampler_up(SS_EFXOversampler *o, double x) {
	for(int i = SS_EFX_OS_TAPS - 1; i > 0; i--) o->input[i] = o->input[i - 1];
	o->input[0] = x;
	/* Zero stuffing: the even taps make the first sample, the odd ones the
	 * second (times 2 for the zeros). */
	double first = 0, second = 0;
	for(int i = 0; i < SS_EFX_OS_TAPS; i += 2) first += o->taps[i] * o->input[i >> 1];
	for(int i = 1; i < SS_EFX_OS_TAPS; i += 2) second += o->taps[i] * o->input[i >> 1];
	o->first = 2 * first;
	o->second = 2 * second;
}
double ss_efx_oversampler_down(SS_EFXOversampler *o, double first, double second) {
	for(int i = SS_EFX_OS_TAPS - 1; i >= 2; i--) o->doubled[i] = o->doubled[i - 2];
	o->doubled[1] = first;
	o->doubled[0] = second;
	double y = 0;
	for(int i = 0; i < SS_EFX_OS_TAPS; i++) y += o->taps[i] * o->doubled[i];
	return y;
}
void ss_efx_oversampler_clear(SS_EFXOversampler *o) {
	memset(o->input, 0, sizeof(o->input));
	memset(o->doubled, 0, sizeof(o->doubled));
}

/* ── State variable filter ───────────────────────────────────────────────── */

void ss_efx_svf_highpass(SS_EFXBiquad *b, double freq, double q) {
	/* The poles of the 32 kHz Chamberlin filter on the analog side, moved to
	 * the host rate's prewarped axis. */
	const double k = 2 * sin(M_PI * freq / SS_GS_HARDWARE_RATE);
	const double dk = k / q;
	const double s2 = 4 - 2 * dk - k * k;
	const double w32 = k / sqrt(s2);
	const double w = prewarp((SS_GS_HARDWARE_RATE / M_PI) * atan(w32), b->sr);
	const double resonance = (k * sqrt(s2)) / (2 * dk);
	/* The Chamberlin high pass is (1 - z^-1)^2 over its poles: 4 s^2 analog. */
	ss_efx_biquad_analog(b, 4 / s2, 0, 0, 1, w / resonance, w * w);
}
void ss_efx_svf_lowpass(SS_EFXBiquad *b, double freq, double q) {
	const double k = 2 * sin(M_PI * freq / SS_GS_HARDWARE_RATE);
	const double dk = k / q;
	const double s2 = 4 - 2 * dk - k * k;
	const double w32 = k / sqrt(s2);
	const double w = prewarp((SS_GS_HARDWARE_RATE / M_PI) * atan(w32), b->sr);
	const double resonance = (k * sqrt(s2)) / (2 * dk);
	/* The Chamberlin low pass is k^2 z^-1 over its poles: unity at DC and a
	 * real zero pair at +-1 on the analog side (8 kHz prewarped at 32 kHz). */
	const double zero = prewarp(SS_GS_HARDWARE_RATE / 4.0, b->sr);
	ss_efx_biquad_analog(b, -(w * w) / (zero * zero), 0, w * w, 1, w / resonance, w * w);
}

/* ── Drive ───────────────────────────────────────────────────────────────── */

/* The level compensation of the guitar drives (DRIVE_B). */
static const uint8_t GUITAR_POST_GAIN[7] = { 58, 58, 29, 21, 17, 15, 14 };
static const uint8_t HUMANIZER_POST_GAIN[11] = { 77, 77, 38, 25, 19, 16, 14, 13, 12, 11, 10 };

static void design_guitar_overdrive(SS_GSFirstOrder *pre1, SS_GSFirstOrder *pre2,
                                    SS_GSFirstOrder *pre3, SS_GSFirstOrder *post,
                                    SS_EFXBiquad *peak) {
	ss_gs_fo_highpass(pre1, 328.5);
	ss_gs_fo_highpass(pre2, 202.9);
	ss_gs_fo_lowpass(pre3, 2368, 1);
	ss_gs_fo_high_shelf(post, 1002, -10.08);
	ss_efx_biquad_off(peak);
}
const SS_EFXDrivePreset SS_EFX_DRIVE_GUITAR_OVERDRIVE = {
	8 * 0.99602 * 0.97959, GUITAR_POST_GAIN, 7, 127.0 / 128.0,
	design_guitar_overdrive, NULL
};

static void design_guitar_distortion(SS_GSFirstOrder *pre1, SS_GSFirstOrder *pre2,
                                     SS_GSFirstOrder *pre3, SS_GSFirstOrder *post,
                                     SS_EFXBiquad *peak) {
	/* The zero sits in the right half plane: the lows come back inverted. */
	ss_gs_fo_pole_zero(pre1, -84.12, 678.1, 1.0083);
	ss_gs_fo_off(pre2);
	ss_gs_fo_lowpass(pre3, 1548, 1);
	ss_gs_fo_high_shelf(post, 202.9, -6.06);
	ss_efx_biquad_peaking(peak, 1063.9, 0.53, -6.02);
}
const SS_EFXDrivePreset SS_EFX_DRIVE_GUITAR_DISTORTION = {
	(32 * 127) / 128.0, GUITAR_POST_GAIN, 7, 1,
	design_guitar_distortion, NULL
};

/* The Distortion of the combinations and multis: a plain 678.1 Hz high pass
 * in front instead of the low cut, and its own level compensation. */
static void design_guitar_distortion_hp(SS_GSFirstOrder *pre1, SS_GSFirstOrder *pre2,
                                        SS_GSFirstOrder *pre3, SS_GSFirstOrder *post,
                                        SS_EFXBiquad *peak) {
	design_guitar_distortion(pre1, pre2, pre3, post, peak);
	ss_gs_fo_highpass(pre1, 678.1);
}
static const uint8_t DISTORTION_HP_POST_GAIN[6] = { 35, 35, 22, 19, 18, 17 };
const SS_EFXDrivePreset SS_EFX_DRIVE_GUITAR_DISTORTION_HP = {
	(32 * 127) / 128.0, DISTORTION_HP_POST_GAIN, 6, 1,
	design_guitar_distortion_hp, NULL
};

static void design_no_filters(SS_GSFirstOrder *pre1, SS_GSFirstOrder *pre2,
                              SS_GSFirstOrder *pre3, SS_GSFirstOrder *post,
                              SS_EFXBiquad *peak) {
	ss_gs_fo_off(pre1); ss_gs_fo_off(pre2); ss_gs_fo_off(pre3);
	ss_gs_fo_off(post);
	ss_efx_biquad_off(peak);
}
const SS_EFXDrivePreset SS_EFX_DRIVE_HUMANIZER = {
	2, HUMANIZER_POST_GAIN, 11, 127.0 / 128.0, design_no_filters, NULL
};
const SS_EFXDrivePreset SS_EFX_DRIVE_ROTARY_MULTI = {
	2, HUMANIZER_POST_GAIN, 11, 0.5, design_no_filters, NULL
};

void ss_efx_drive_init(SS_EFXDrive *d, double sr) {
	ss_gs_fo_init(&d->dcBlocker, sr);
	ss_gs_fo_highpass(&d->dcBlocker, 19.88);
	ss_gs_fo_init(&d->pre1, sr);
	ss_gs_fo_init(&d->pre2, sr);
	ss_gs_fo_init(&d->pre3, sr);
	ss_gs_fo_init(&d->post, sr);
	ss_efx_biquad_init(&d->peak, sr);
	ss_efx_biquad_init(&d->bassPre, sr);
	ss_efx_biquad_init(&d->bassPost, sr);
	d->oversampler = sr < SS_GS_HARDWARE_RATE
		? (SS_EFXOversampler *)malloc(sizeof(SS_EFXOversampler)) : NULL;
	if(d->oversampler) ss_efx_oversampler_init(d->oversampler);
	d->preset = &SS_EFX_DRIVE_GUITAR_OVERDRIVE;
	d->bass = false;
	d->input = 0; d->gain = 0; d->postGain = 0;
}
void ss_efx_drive_free(SS_EFXDrive *d) {
	free(d->oversampler);
	d->oversampler = NULL;
}
void ss_efx_drive_set_preset(SS_EFXDrive *d, const SS_EFXDrivePreset *preset) {
	d->preset = preset;
	preset->design(&d->pre1, &d->pre2, &d->pre3, &d->post, &d->peak);
	d->bass = preset->designBass != NULL;
	if(preset->designBass) preset->designBass(&d->bassPre, &d->bassPost);
	else {
		ss_efx_biquad_off(&d->bassPre);
		ss_efx_biquad_off(&d->bassPost);
	}
}
void ss_efx_drive_set_drive(SS_EFXDrive *d, int drive) {
	const SS_EFXDrivePreset *p = d->preset;
	const int dn = drive < 1 ? 1 : drive;
	d->gain = p->gain * dn;
	const int index = dn < p->postGainLength ? dn : p->postGainLength - 1;
	d->postGain = (p->postGain[index] / 128.0) * p->postFilterGain;
}

/* The hard clip and the waveshaper: linear (x 0.875) below a quarter of
 * full scale, then a quadratic saturation flattening out at full scale. */
static double drive_shape(double x) {
	const double c = fmax(-1, fmin(1, x));
	return c * (0.875 - 0.5 * fmax(0, 0.9921875 * fabs(c) - 0.25));
}

double ss_efx_drive_process(SS_EFXDrive *d, double x) {
	const double blocked = ss_gs_fo_process(&d->dcBlocker, (float)x);
	d->input = blocked;
	double y = ss_gs_fo_process(&d->pre1, (float)blocked);
	y = ss_gs_fo_process(&d->pre2, (float)y);
	y = ss_gs_fo_process(&d->pre3, (float)y);
	if(d->bass) y = ss_efx_biquad_process(&d->bassPre, y);
	y *= d->gain;
	if(d->oversampler) {
		ss_efx_oversampler_up(d->oversampler, y);
		y = ss_efx_oversampler_down(d->oversampler,
			drive_shape(d->oversampler->first),
			drive_shape(d->oversampler->second));
	} else {
		y = drive_shape(y);
	}
	y = ss_efx_biquad_process(&d->peak, (double)ss_gs_fo_process(&d->post, (float)y));
	if(d->bass) y = ss_efx_biquad_process(&d->bassPost, y);
	return d->postGain * y;
}
void ss_efx_drive_clear(SS_EFXDrive *d) {
	ss_gs_fo_clear(&d->dcBlocker);
	d->input = 0;
	ss_gs_fo_clear(&d->pre1); ss_gs_fo_clear(&d->pre2); ss_gs_fo_clear(&d->pre3);
	ss_gs_fo_clear(&d->post);
	ss_efx_biquad_clear(&d->peak);
	ss_efx_biquad_clear(&d->bassPre); ss_efx_biquad_clear(&d->bassPost);
	if(d->oversampler) ss_efx_oversampler_clear(d->oversampler);
}

/* ── Amp simulator ───────────────────────────────────────────────────────── */

void ss_efx_amp_sim_init(SS_EFXAmpSim *a, double sr) {
	ss_gs_fo_init(&a->shelf, sr);
	ss_efx_biquad_init(&a->highPass, sr);
	ss_efx_biquad_init(&a->cabinet, sr);
	ss_efx_biquad_init(&a->lowPass, sr);
	/* The cabinet echo of the 3 Stack: 27 samples on the hardware. */
	a->combDelay = (27.0 / SS_GS_HARDWARE_RATE) * sr;
	ss_gs_delay_init(&a->comb, (unsigned)ceil(a->combDelay) + 1);
	a->gain = 0; a->echo = 0;
}
void ss_efx_amp_sim_free(SS_EFXAmpSim *a) { ss_gs_delay_free(&a->comb); }
void ss_efx_amp_sim_set_type(SS_EFXAmpSim *a, int type) {
	switch(type) {
		case 0: /* Small */
			ss_gs_fo_low_shelf(&a->shelf, 995, -6);
			ss_efx_svf_highpass(&a->highPass, 200, 128.0 / 85);
			/* +6 dB at 500 Hz */
			ss_efx_biquad_pole_zero(&a->cabinet, 499.4, 2, 499.1, 1);
			ss_efx_svf_lowpass(&a->lowPass, 4000, 128.0 / 85);
			a->gain = 0.565; a->echo = 0;
			break;
		case 1: /* Built-In: -10 dB at 396 Hz */
			ss_gs_fo_off(&a->shelf);
			ss_efx_svf_highpass(&a->highPass, 100, 128.0 / 127);
			ss_efx_biquad_pole_zero(&a->cabinet, 395.7, 0.4946, 395.3, 1.5645);
			ss_efx_svf_lowpass(&a->lowPass, 4000, 128.0 / 127);
			a->gain = 1.7543; a->echo = 0;
			break;
		case 2: /* 2 Stack */
			ss_gs_fo_off(&a->shelf);
			ss_efx_svf_highpass(&a->highPass, 100, 128.0 / 85);
			ss_efx_biquad_off(&a->cabinet);
			ss_efx_svf_lowpass(&a->lowPass, 3500, 128.0 / 85);
			a->gain = 1.0749; a->echo = 0;
			break;
		default: /* 3 Stack: a resonance at 95 Hz over a dip at 109 Hz, +2.4 dB at DC */
			ss_gs_fo_low_shelf(&a->shelf, 1390, -6);
			ss_efx_svf_highpass(&a->highPass, 100, 2);
			ss_efx_biquad_pole_zero(&a->cabinet, 94.94, 2.575, 109.1, 1.85);
			ss_efx_svf_lowpass(&a->lowPass, 4000, 128.0 / 85);
			a->gain = 1.3038; a->echo = 0.4648;
			break;
	}
}
double ss_efx_amp_sim_process(SS_EFXAmpSim *a, double x) {
	double y = ss_efx_biquad_process(&a->highPass, (double)ss_gs_fo_process(&a->shelf, (float)x));
	y = ss_efx_biquad_process(&a->cabinet, y);
	y = ss_efx_biquad_process(&a->lowPass, y);
	ss_gs_delay_write(&a->comb, (float)y);
	return a->gain * y + a->echo * ss_gs_delay_read_linear(&a->comb, a->combDelay);
}
void ss_efx_amp_sim_clear(SS_EFXAmpSim *a) {
	ss_gs_fo_clear(&a->shelf);
	ss_efx_biquad_clear(&a->highPass);
	ss_efx_biquad_clear(&a->cabinet);
	ss_efx_biquad_clear(&a->lowPass);
	ss_gs_delay_clear(&a->comb);
}