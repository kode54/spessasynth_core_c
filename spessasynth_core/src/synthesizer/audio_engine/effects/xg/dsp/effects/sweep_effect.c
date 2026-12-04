/*
 * sweep_effect.c
 * Port of upstream effects/xg/implementation/dsp/effects/sweep_effect.ts.
 */
#include "sweep_effect.h"
#include "../conversion.h"

void ss_xg_sweep_init(SweepCommon *s, double sampleRate) {
	ss_xg_input_eq_init(&s->eq, sampleRate, 5, -1);
	ss_dsp_lfo_init(&s->lfo, sampleRate);
	s->bottom = 0; s->span = 0;
}
void ss_xg_sweep_clear(SweepCommon *s) {
	ss_xg_input_eq_clear(&s->eq);
	s->lfo.phase = SS_XG_LFO_START;
}
void ss_xg_sweep_update_begin(SweepCommon *s, const int16_t *p) {
	ss_xg_input_eq_set(&s->eq, p);
	ss_dsp_lfo_set_rate(&s->lfo, ss_xg_lfo_frequency(p[0]));
	s->bottom = p[2];
	s->span = ((127 - p[2]) * p[1]) / 127.0;
}
