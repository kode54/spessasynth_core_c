/*
 * formant_filter.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/formant_filter.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>

#include "formant_filter.h"
#include "../hardware.h"

/* The vowels a, i, u, e, o as the hardware's coefficient words:
 * f1 q1 low1 band1 f2 q2 high2 band2. Formant 1 and 2 peak at about 1028 and
 * 1837 Hz (a), 288 and 3470 Hz (i), 157 and 918 Hz (u), 550 and 2428 Hz (e),
 * 550 and 525 Hz (o). */
static const uint16_t VOWEL_WORDS[5][8] = {
	{ 0x19a2, 0x0f80, 0x1800, 0x3f80, 0x0b52, 0x1300, 0x0900, 0x1800 },
	{ 0x073c, 0x1c00, 0x1800, 0x2000, 0x1490, 0x1b00, 0x0f80, 0x1e80 },
	{ 0x03f2, 0x1000, 0x3000, 0x02d0, 0x05c0, 0x0700, 0x2000, 0x3000 },
	{ 0x0dcf, 0x1e00, 0x1800, 0x2000, 0x0ebe, 0x1700, 0x1600, 0x2180 },
	{ 0x0dcf, 0x1580, 0x2a80, 0x1e00, 0x0349, 0x0980, 0x1600, 0x1a80 }
};

/* Each vowel's columns divided into their coefficients (the f2 word is
 * scaled by 8192, not 32768). */
typedef struct {
	double f1, q1, low1, band1, f2, q2, high2, band2;
} Vowel;

static void unpack_vowel(int vowel, Vowel *v) {
	const uint16_t *w = VOWEL_WORDS[vowel];
	v->f1 = w[0] / 32768.0;
	v->q1 = w[1] / 32768.0;
	v->low1 = w[2] / 8192.0;
	v->band1 = w[3] / 8192.0;
	v->f2 = w[4] / 8192.0;
	v->q2 = w[5] / 32768.0;
	v->high2 = w[6] / 8192.0;
	v->band2 = w[7] / 8192.0;
}

/* The gain of each formant's taps. */
#define TAP_GAIN 1.25

void ss_gs_formant_bank_init(SS_GSFormantBank *b, double sr) {
	ss_efx_biquad_init(&b->formant1, sr);
	ss_efx_biquad_init(&b->formant2, sr);
	ss_gs_fo_init(&b->average, sr);
	ss_gs_fo_lowpass(&b->average, 8000.0, 1.0);
	b->scale = SS_GS_HARDWARE_RATE / sr;
}

/* The poles of a formant and the scale of s that keeps their frequency at the
 * host rate: f is the frequency coefficient, q the damping (about 1/Q). */
static void formant_prototype(double f, double q, double scale, double sr,
                              double *s2, double *l) {
	const double s = 4 - 2 * f * q - f * f;
	const double w32 = f / sqrt(s);
	*s2 = s;
	*l = scale == 1 ? 1.0
		: w32 / ss_gs_fo_prewarp((SS_GS_HARDWARE_RATE / M_PI) * atan(w32), sr);
}

void ss_gs_formant_bank_load(SS_GSFormantBank *b, int vowel) {
	Vowel v;
	unpack_vowel(vowel, &v);
	/* The Chamberlin filter on its input (x + x[n-1]) / 2, on the analog side
	 * (s normalized to 64000 rad/s): poles s2 s^2 + 2 F q s + F^2, over them
	 * the low pass q F^2 (1 - s), the band pass 2 q F s, and the high pass
	 * 4 q s^2 / (1 + s). */
	double f = v.f1, s2, l;
	formant_prototype(f, v.q1, b->scale, b->formant1.sr, &s2, &l);
	{
		const double k = TAP_GAIN * v.q1 * f;
		ss_efx_biquad_analog(&b->formant1,
			0, k * (2 * v.band1 - v.low1 * f) * l, k * v.low1 * f,
			s2 * l * l, 2 * f * v.q1 * l, f * f);
	}
	f = v.f2;
	formant_prototype(f, v.q2, b->scale, b->formant2.sr, &s2, &l);
	{
		const double k = 2 * TAP_GAIN * v.q2;
		/* 1 / (1 + s) is the average filter. */
		ss_efx_biquad_analog(&b->formant2,
			k * (2 * v.high2 + f * v.band2) * l * l, k * f * v.band2 * l, 0,
			s2 * l * l, 2 * f * v.q2 * l, f * f);
	}
}

double ss_gs_formant_bank_process(SS_GSFormantBank *b, double x) {
	const double y1 = ss_efx_biquad_process(&b->formant1, x);
	const double y2 = ss_efx_biquad_process(&b->formant2, x);
	return y1 + ss_gs_fo_process(&b->average, y2);
}

void ss_gs_formant_bank_clear(SS_GSFormantBank *b) {
	ss_efx_biquad_clear(&b->formant1);
	ss_efx_biquad_clear(&b->formant2);
	ss_gs_fo_clear(&b->average);
}

void ss_gs_formant_filter_init(SS_GSFormantFilter *f, double sr) {
	f->sample_rate = sr;
	ss_gs_formant_bank_init(&f->bankA, sr);
	ss_gs_formant_bank_init(&f->bankB, sr);
	ss_gs_formant_filter_clear(f);
}

void ss_gs_formant_filter_set_vowel(SS_GSFormantFilter *f, int vowel) {
	if(vowel == f->vowel) return;
	f->vowel = vowel;
	f->onB = !f->onB;
	ss_gs_formant_bank_load(f->onB ? &f->bankB : &f->bankA, vowel);
	f->target = f->onB ? -1.0 : 0.0;
}

void ss_gs_formant_filter_set_accel(SS_GSFormantFilter *f, double seconds) {
	f->rate = 1 - pow(1 - 1 / (SS_GS_HARDWARE_RATE * seconds),
		SS_GS_HARDWARE_RATE / f->sample_rate);
}

double ss_gs_formant_filter_process(SS_GSFormantFilter *f, double x) {
	const double r = (f->fade += f->rate * (f->target - f->fade));
	/* Bank B comes in with a negative weight: halfway the banks subtract. */
	return (1 + r) * ss_gs_formant_bank_process(&f->bankA, x)
		+ r * ss_gs_formant_bank_process(&f->bankB, x);
}

void ss_gs_formant_filter_clear(SS_GSFormantFilter *f) {
	ss_gs_formant_bank_clear(&f->bankA);
	ss_gs_formant_bank_clear(&f->bankB);
	ss_gs_formant_bank_load(&f->bankA, 0);
	ss_gs_formant_bank_load(&f->bankB, 1);
	f->vowel = 0;
	f->onB = false;
	f->target = 0;
	f->fade = 0;
}
