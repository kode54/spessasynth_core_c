/*
 * bass_amp_simulator.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/bass_amp_simulator.ts.
 */
#include "bass_amp_simulator.h"
#include "state_variable_filter.h"

void ss_efx_bass_amp_sim_init(SS_EFXBassAmpSim *a, double sr) {
	ss_gs_fo_init(&a->highPass, sr);
	ss_efx_biquad_init(&a->resonantHighPass, sr);
	ss_efx_biquad_init(&a->lowPass, sr);
	a->gain = 0;
}
void ss_efx_bass_amp_sim_set_type(SS_EFXBassAmpSim *a, int type) {
	switch(type) {
		case 0:
			ss_gs_fo_highpass_gain(&a->highPass, 39.945, 0.99608);
			ss_efx_svf_highpass(&a->resonantHighPass, 162.43, 4);
			ss_efx_svf_lowpass(&a->lowPass, 2000, 4);
			a->gain = 0.5 * (127.0 / 128.0) * 0.9375;
			break;
		case 1:
			ss_gs_fo_highpass_gain(&a->highPass, 80.2, 1);
			/* The resonant high pass is off, which leaves half of its input
			 * gain. */
			ss_efx_biquad_off(&a->resonantHighPass);
			ss_efx_svf_lowpass(&a->lowPass, 2000, 8);
			a->gain = 0.25 * (127.0 / 128.0) * 2.5;
			break;
		default:
			ss_gs_fo_off(&a->highPass);
			ss_efx_svf_highpass(&a->resonantHighPass, 39.945, 4);
			ss_efx_svf_lowpass(&a->lowPass, 4000, 4);
			a->gain = (127.0 / 128.0) * 0.5 * (127.0 / 128.0) * 1.875;
			break;
	}
}
double ss_efx_bass_amp_sim_process(SS_EFXBassAmpSim *a, double x) {
	return a->gain * ss_efx_biquad_process(&a->lowPass,
		ss_efx_biquad_process(&a->resonantHighPass,
			(double)ss_gs_fo_process(&a->highPass, (float)x)));
}
void ss_efx_bass_amp_sim_clear(SS_EFXBassAmpSim *a) {
	ss_gs_fo_clear(&a->highPass);
	ss_efx_biquad_clear(&a->resonantHighPass);
	ss_efx_biquad_clear(&a->lowPass);
}
