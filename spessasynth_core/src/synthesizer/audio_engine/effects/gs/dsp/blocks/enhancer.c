/*
 * enhancer.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/enhancer.ts.
 */
#include "enhancer.h"

void ss_efx_enhancer_init(SS_EFXEnhancer *m, double sr) {
	ss_gs_fo_init(&m->dc_blocker, sr);
	ss_gs_fo_highpass(&m->dc_blocker, SS_GS_DC_BLOCKER_HZ);
	ss_gs_fo_init(&m->high_a, sr);
	ss_gs_fo_highpass(&m->high_a, SS_EFX_ENHANCER_HP_A_HZ);
	ss_gs_fo_init(&m->high_b, sr);
	ss_gs_fo_highpass(&m->high_b, SS_EFX_ENHANCER_HP_B_HZ);
	m->wet = 0.0;
}

void ss_efx_enhancer_set(SS_EFXEnhancer *m, double sensitivity, double mix) {
	m->wet = sensitivity * mix;
}

double ss_efx_enhancer_process(SS_EFXEnhancer *m, double x) {
	const double dry = (double)ss_gs_fo_process(&m->dc_blocker, (float)x);
	const double wet = (double)ss_gs_fo_process(&m->high_b,
		(float)ss_gs_fo_process(&m->high_a, (float)dry));
	return dry + m->wet * wet;
}

void ss_efx_enhancer_clear(SS_EFXEnhancer *m) {
	ss_gs_fo_clear(&m->dc_blocker);
	ss_gs_fo_clear(&m->high_a);
	ss_gs_fo_clear(&m->high_b);
}
