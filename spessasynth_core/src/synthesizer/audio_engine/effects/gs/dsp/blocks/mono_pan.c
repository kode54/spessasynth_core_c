/*
 * mono_pan.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/mono_pan.ts.
 */
#include "mono_pan.h"
#include "../glue.h"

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
