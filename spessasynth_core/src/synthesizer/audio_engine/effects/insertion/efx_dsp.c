/*
 * efx_dsp.c
 * Shared DSP for the GS insertion (EFX) types. Port of upstream
 * effects/gs/implementation/dsp/{glue,peaking_table}.ts and
 * blocks/{biquad,peaking_band}.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>

#include "efx_dsp.h"
#include "peaking_table.h"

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