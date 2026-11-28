/*
 * state_variable_filter.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/state_variable_filter.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>

#include "state_variable_filter.h"
#include "first_order_filter.h"
#include "../hardware.h"

void ss_efx_svf_highpass(SS_EFXBiquad *b, double freq, double q) {
	/* The poles of the 32 kHz Chamberlin filter on the analog side, moved to
	 * the host rate's prewarped axis. */
	const double k = 2 * sin(M_PI * freq / SS_GS_HARDWARE_RATE);
	const double dk = k / q;
	const double s2 = 4 - 2 * dk - k * k;
	const double w32 = k / sqrt(s2);
	const double w = ss_gs_fo_prewarp((SS_GS_HARDWARE_RATE / M_PI) * atan(w32), b->sr);
	const double resonance = (k * sqrt(s2)) / (2 * dk);
	/* The Chamberlin high pass is (1 - z^-1)^2 over its poles: 4 s^2 analog. */
	ss_efx_biquad_analog(b, 4 / s2, 0, 0, 1, w / resonance, w * w);
}
void ss_efx_svf_lowpass(SS_EFXBiquad *b, double freq, double q) {
	const double k = 2 * sin(M_PI * freq / SS_GS_HARDWARE_RATE);
	const double dk = k / q;
	const double s2 = 4 - 2 * dk - k * k;
	const double w32 = k / sqrt(s2);
	const double w = ss_gs_fo_prewarp((SS_GS_HARDWARE_RATE / M_PI) * atan(w32), b->sr);
	const double resonance = (k * sqrt(s2)) / (2 * dk);
	/* The Chamberlin low pass is k^2 z^-1 over its poles: unity at DC and a
	 * real zero pair at +-1 on the analog side (8 kHz prewarped at 32 kHz). */
	const double zero = ss_gs_fo_prewarp(SS_GS_HARDWARE_RATE / 4.0, b->sr);
	ss_efx_biquad_analog(b, -(w * w) / (zero * zero), 0, w * w, 1, w / resonance, w * w);
}
