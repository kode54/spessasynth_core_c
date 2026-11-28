/*
 * wah.h
 * The wah: a resonant low/band pass whose cutoff follows the Manual, a
 * triangle LFO and an envelope follower on the input. Port of upstream
 * effects/gs/implementation/dsp/blocks/wah.ts.
 */
#ifndef SS_GS_BLOCKS_WAH_H
#define SS_GS_BLOCKS_WAH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "biquad.h"
#include "lfo.h"
#include "first_order_filter.h"

typedef struct {
	SS_EFXBiquad filter;
	SS_GSLfo lfo;
	SS_GSFirstOrder side1, side2;
	double scale, attack, attack_seed, release, smoothing;
	bool band_pass, up, envelope_on;
	double peak, peak_value, manual, sensitivity, depth;
	double envelope, coefficient, last_coefficient, last_damping;
} SS_EFXWah;

void ss_efx_wah_init(SS_EFXWah *w, double sr);
void ss_efx_wah_set_filter_type(SS_EFXWah *w, bool band_pass);
void ss_efx_wah_set_peak(SS_EFXWah *w, int value);
void ss_efx_wah_set_manual(SS_EFXWah *w, double manual);
void ss_efx_wah_set_sensitivity(SS_EFXWah *w, double sens);
void ss_efx_wah_set_rate(SS_EFXWah *w, double hz);
void ss_efx_wah_set_depth(SS_EFXWah *w, double depth);
void ss_efx_wah_set_polarity(SS_EFXWah *w, bool up);
void ss_efx_wah_set_envelope(SS_EFXWah *w, bool on);
double ss_efx_wah_process(SS_EFXWah *w, double x);
void ss_efx_wah_clear(SS_EFXWah *w);

#endif /* SS_GS_BLOCKS_WAH_H */
