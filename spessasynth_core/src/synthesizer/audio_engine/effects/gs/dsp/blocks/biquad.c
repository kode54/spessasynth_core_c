/*
 * biquad.c
 * Thin wrapper over the shared SVF section (post-refactor the GS biquad is an SVF).
 */
#include "biquad.h"

void ss_efx_biquad_init(SS_EFXBiquad *b, double sr) {
	ss_dsp_svf_init(&b->svf, sr);
	b->sr = sr;
}
void ss_efx_biquad_off(SS_EFXBiquad *b) { ss_dsp_svf_off(&b->svf); }
void ss_efx_biquad_analog(SS_EFXBiquad *b, double n2, double n1, double n0,
                          double d2, double d1, double d0) {
	ss_dsp_svf_analog(&b->svf, n2, n1, n0, d2, d1, d0);
}
void ss_efx_biquad_pole_zero(SS_EFXBiquad *b, double pole, double poleQ,
                             double zero, double zeroQ) {
	ss_dsp_svf_pole_zero(&b->svf, pole, poleQ, zero, zeroQ);
}
void ss_efx_biquad_peaking(SS_EFXBiquad *b, double freq, double q, double gainDb) {
	ss_dsp_svf_peaking(&b->svf, freq, q, gainDb);
}
double ss_efx_biquad_process(SS_EFXBiquad *b, double x) {
	return ss_dsp_svf_process(&b->svf, x);
}
void ss_efx_biquad_clear(SS_EFXBiquad *b) { ss_dsp_svf_clear(&b->svf); }
