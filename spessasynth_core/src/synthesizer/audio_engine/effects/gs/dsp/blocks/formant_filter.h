/*
 * formant_filter.h
 * The Humanizer's vowel filter: two banks of two formants, each bank a 32 kHz
 * Chamberlin state-variable filter pair (a low/band tap on one, a high/band
 * tap on the other). A new vowel loads into the idle bank and a ramp
 * crossfades over: the output is (1 + r) A + r B with r from 0 (bank A) to -1
 * (bank B), so a vowel in bank B comes out inverted and halfway the banks
 * subtract. Port of upstream
 * effects/gs/implementation/dsp/blocks/formant_filter.ts.
 */
#ifndef SS_GS_BLOCKS_FORMANT_FILTER_H
#define SS_GS_BLOCKS_FORMANT_FILTER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "biquad.h"
#include "first_order_filter.h"

/* One bank: the two formants of a vowel, summed. */
typedef struct {
	SS_EFXBiquad formant1, formant2;
	/* Formant 2's share of the input's (x + x[n-1]) / 2 that its high pass
	 * does not cancel. */
	SS_GSFirstOrder average;
	/* 32 kHz over the host rate. */
	double scale;
} SS_GSFormantBank;

void ss_gs_formant_bank_init(SS_GSFormantBank *b, double sr);
/* vowel is 0-4 (a, i, u, e, o). */
void ss_gs_formant_bank_load(SS_GSFormantBank *b, int vowel);
double ss_gs_formant_bank_process(SS_GSFormantBank *b, double x);
void ss_gs_formant_bank_clear(SS_GSFormantBank *b);

typedef struct {
	SS_GSFormantBank bankA, bankB;
	double sample_rate;
	int vowel;
	/* The bank the crossfade moves to (false for A). */
	bool onB;
	double target, fade, rate;
} SS_GSFormantFilter;

void ss_gs_formant_filter_init(SS_GSFormantFilter *f, double sr);
/* Loads a vowel into the idle bank and crossfades to it, if it is not the
 * current one. */
void ss_gs_formant_filter_set_vowel(SS_GSFormantFilter *f, int vowel);
/* The crossfade's time constant in seconds. */
void ss_gs_formant_filter_set_accel(SS_GSFormantFilter *f, double seconds);
double ss_gs_formant_filter_process(SS_GSFormantFilter *f, double x);
/* Clears the filters and starts on vowel a in bank A (bank B holds i, as
 * after a type select). */
void ss_gs_formant_filter_clear(SS_GSFormantFilter *f);

#endif /* SS_GS_BLOCKS_FORMANT_FILTER_H */
