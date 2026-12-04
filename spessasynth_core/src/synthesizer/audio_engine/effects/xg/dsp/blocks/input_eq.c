/*
 * input_eq.c
 * Port of upstream effects/xg/implementation/dsp/blocks/input_eq.ts.
 */
#include "input_eq.h"
#include "../conversion.h"

void ss_xg_input_eq_init(SS_XGInputEQ *e, double sampleRate, int shelves, int mid) {
	e->shelves = shelves;
	e->mid = mid;
	e->has_mid = mid >= 0;
	ss_dsp_fo_init(&e->lowLeft, sampleRate);
	ss_dsp_fo_init(&e->highLeft, sampleRate);
	ss_dsp_fo_init(&e->lowRight, sampleRate);
	ss_dsp_fo_init(&e->highRight, sampleRate);
	if(e->has_mid) {
		ss_dsp_svf_init(&e->midLeft, sampleRate);
		ss_dsp_svf_init(&e->midRight, sampleRate);
	}
}
void ss_xg_input_eq_set(SS_XGInputEQ *e, const int16_t *parameters) {
	const int s = e->shelves;
	const double lowFrequency = ss_xg_eq_frequency(parameters[s]);
	const double lowGain = ss_xg_eq_gain(parameters[s + 1]);
	const double highFrequency = ss_xg_eq_frequency(parameters[s + 2]);
	const double highGain = ss_xg_eq_gain(parameters[s + 3]);
	ss_dsp_fo_low_shelf_plateau(&e->lowLeft, lowFrequency, lowGain);
	ss_dsp_fo_low_shelf_plateau(&e->lowRight, lowFrequency, lowGain);
	ss_dsp_fo_high_shelf_plateau(&e->highLeft, highFrequency, highGain);
	ss_dsp_fo_high_shelf_plateau(&e->highRight, highFrequency, highGain);
	if(!e->has_mid) return;
	const double gain = ss_xg_eq_gain(parameters[e->mid + 1]);
	if(gain == 0) {
		ss_dsp_svf_off(&e->midLeft);
		ss_dsp_svf_off(&e->midRight);
		return;
	}
	const double frequency = ss_xg_eq_frequency(parameters[e->mid]);
	const double q = ss_xg_eq_q(parameters[e->mid + 2]);
	ss_dsp_svf_peaking(&e->midLeft, frequency, q, gain);
	ss_dsp_svf_peaking(&e->midRight, frequency, q, gain);
}
double ss_xg_input_eq_process_left(SS_XGInputEQ *e, double x) {
	const double y = e->has_mid ? ss_dsp_svf_process(&e->midLeft, x) : x;
	return ss_dsp_fo_process(&e->highLeft, ss_dsp_fo_process(&e->lowLeft, y));
}
double ss_xg_input_eq_process_right(SS_XGInputEQ *e, double x) {
	const double y = e->has_mid ? ss_dsp_svf_process(&e->midRight, x) : x;
	return ss_dsp_fo_process(&e->highRight, ss_dsp_fo_process(&e->lowRight, y));
}
void ss_xg_input_eq_clear(SS_XGInputEQ *e) {
	ss_dsp_fo_clear(&e->lowLeft);
	ss_dsp_fo_clear(&e->highLeft);
	ss_dsp_fo_clear(&e->lowRight);
	ss_dsp_fo_clear(&e->highRight);
	if(e->has_mid) {
		ss_dsp_svf_clear(&e->midLeft);
		ss_dsp_svf_clear(&e->midRight);
	}
}
