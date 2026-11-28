/*
 * amp_simulator.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/amp_simulator.ts.
 */
#include <math.h>

#include "amp_simulator.h"
#include "state_variable_filter.h"
#include "../hardware.h"

void ss_efx_amp_sim_init(SS_EFXAmpSim *a, double sr) {
	ss_gs_fo_init(&a->shelf, sr);
	ss_efx_biquad_init(&a->highPass, sr);
	ss_efx_biquad_init(&a->cabinet, sr);
	ss_efx_biquad_init(&a->lowPass, sr);
	/* The cabinet echo of the 3 Stack: 27 samples on the hardware. */
	a->combDelay = (27.0 / SS_GS_HARDWARE_RATE) * sr;
	ss_gs_delay_init(&a->comb, (unsigned)ceil(a->combDelay) + 1);
	a->gain = 0; a->echo = 0;
}
void ss_efx_amp_sim_free(SS_EFXAmpSim *a) { ss_gs_delay_free(&a->comb); }
void ss_efx_amp_sim_set_type(SS_EFXAmpSim *a, int type) {
	switch(type) {
		case 0: /* Small */
			ss_gs_fo_low_shelf(&a->shelf, 995, -6);
			ss_efx_svf_highpass(&a->highPass, 200, 128.0 / 85);
			/* +6 dB at 500 Hz */
			ss_efx_biquad_pole_zero(&a->cabinet, 499.4, 2, 499.1, 1);
			ss_efx_svf_lowpass(&a->lowPass, 4000, 128.0 / 85);
			a->gain = 0.565; a->echo = 0;
			break;
		case 1: /* Built-In: -10 dB at 396 Hz */
			ss_gs_fo_off(&a->shelf);
			ss_efx_svf_highpass(&a->highPass, 100, 128.0 / 127);
			ss_efx_biquad_pole_zero(&a->cabinet, 395.7, 0.4946, 395.3, 1.5645);
			ss_efx_svf_lowpass(&a->lowPass, 4000, 128.0 / 127);
			a->gain = 1.7543; a->echo = 0;
			break;
		case 2: /* 2 Stack */
			ss_gs_fo_off(&a->shelf);
			ss_efx_svf_highpass(&a->highPass, 100, 128.0 / 85);
			ss_efx_biquad_off(&a->cabinet);
			ss_efx_svf_lowpass(&a->lowPass, 3500, 128.0 / 85);
			a->gain = 1.0749; a->echo = 0;
			break;
		default: /* 3 Stack: a resonance at 95 Hz over a dip at 109 Hz, +2.4 dB at DC */
			ss_gs_fo_low_shelf(&a->shelf, 1390, -6);
			ss_efx_svf_highpass(&a->highPass, 100, 2);
			ss_efx_biquad_pole_zero(&a->cabinet, 94.94, 2.575, 109.1, 1.85);
			ss_efx_svf_lowpass(&a->lowPass, 4000, 128.0 / 85);
			a->gain = 1.3038; a->echo = 0.4648;
			break;
	}
}
double ss_efx_amp_sim_process(SS_EFXAmpSim *a, double x) {
	double y = ss_efx_biquad_process(&a->highPass, (double)ss_gs_fo_process(&a->shelf, (float)x));
	y = ss_efx_biquad_process(&a->cabinet, y);
	y = ss_efx_biquad_process(&a->lowPass, y);
	ss_gs_delay_write(&a->comb, (float)y);
	return a->gain * y + a->echo * ss_gs_delay_read_linear(&a->comb, a->combDelay);
}
void ss_efx_amp_sim_clear(SS_EFXAmpSim *a) {
	ss_gs_fo_clear(&a->shelf);
	ss_efx_biquad_clear(&a->highPass);
	ss_efx_biquad_clear(&a->cabinet);
	ss_efx_biquad_clear(&a->lowPass);
	ss_gs_delay_clear(&a->comb);
}
