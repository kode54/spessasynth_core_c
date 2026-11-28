/*
 * mono_mix.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/mono_mix.ts.
 */
#include "mono_mix.h"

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
