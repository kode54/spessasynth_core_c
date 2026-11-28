/*
 * stereo_output.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/stereo_output.ts.
 */
#include "stereo_output.h"
#include "../glue.h"

void ss_gs_stereo_output_init(SS_GSStereoOutput *o, double sample_rate) {
	ss_efx_shelf_eq_init(&o->shelves_l, sample_rate);
	ss_efx_shelf_eq_init(&o->shelves_r, sample_rate);
	o->left = o->right = 0;
	o->dry = o->wet = o->gain = 0;
}
void ss_gs_stereo_output_set(SS_GSStereoOutput *o, int balance, int low, int high,
                             double gain) {
	o->dry = ss_efx_balance_dry(balance);
	o->wet = ss_efx_balance_wet(balance);
	ss_efx_shelf_eq_set_low(&o->shelves_l, SS_EFX_SHELF_LOW_200, ss_efx_shelf_gain(low));
	ss_efx_shelf_eq_set_high(&o->shelves_l, SS_EFX_SHELF_HIGH_4K, ss_efx_shelf_gain(high));
	ss_efx_shelf_eq_set_low(&o->shelves_r, SS_EFX_SHELF_LOW_200, ss_efx_shelf_gain(low));
	ss_efx_shelf_eq_set_high(&o->shelves_r, SS_EFX_SHELF_HIGH_4K, ss_efx_shelf_gain(high));
	o->gain = gain;
}
void ss_gs_stereo_output_process(SS_GSStereoOutput *o, double dry_l, double wet_l,
                                 double dry_r, double wet_r) {
	const double dry = o->dry, wet = o->wet, gain = o->gain;
	o->left = ss_efx_shelf_eq_process(&o->shelves_l, dry * dry_l + wet * wet_l) * gain;
	o->right = ss_efx_shelf_eq_process(&o->shelves_r, dry * dry_r + wet * wet_r) * gain;
}
void ss_gs_stereo_output_clear(SS_GSStereoOutput *o) {
	ss_efx_shelf_eq_clear(&o->shelves_l);
	ss_efx_shelf_eq_clear(&o->shelves_r);
	o->left = o->right = 0;
}
