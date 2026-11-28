/*
 * lfo.c
 * Port of upstream effects/gs/implementation/dsp/blocks/lfo.ts.
 */
#include "lfo.h"

void ss_gs_lfo_init(SS_GSLfo *l, double sr) {
	l->phase = 0; l->increment = 0; l->sr = sr;
}
void ss_gs_lfo_set_rate(SS_GSLfo *l, double hz) {
	l->increment = (2 * hz) / l->sr;
}
double ss_gs_lfo_process(SS_GSLfo *l) {
	double phase = l->phase + l->increment;
	if(phase >= 1) phase -= 2;
	l->phase = phase;
	return phase;
}
void ss_gs_lfo_clear(SS_GSLfo *l) { l->phase = 0; }
