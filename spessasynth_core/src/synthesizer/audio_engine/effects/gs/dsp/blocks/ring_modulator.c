/*
 * ring_modulator.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/ring_modulator.ts.
 */
#include <math.h>

#include "ring_modulator.h"

/* The hardware's parabolic sine over the LFO ramp (-1 to 1). */
static double parabolic_sine(double phase) {
	return 4 * phase * (1 - fabs(phase));
}

void ss_efx_ring_mod_init(SS_EFXRingMod *m, double sr) {
	ss_gs_lfo_init(&m->lfo, sr);
	m->carrier = 0;
	m->sampleRate = sr;
	m->frequency = 0;
	m->startDelay = 0;
	m->pending = true;
}
void ss_efx_ring_mod_set_frequency(SS_EFXRingMod *m, double hz) {
	m->frequency = hz;
	ss_gs_lfo_set_rate(&m->lfo, hz);
}
void ss_efx_ring_mod_set_start_delay(SS_EFXRingMod *m, double samples) {
	m->startDelay = samples;
}
void ss_efx_ring_mod_process(SS_EFXRingMod *m) {
	SS_GSLfo *lfo = &m->lfo;
	if(m->pending) {
		/* The first step after a clear: the phase starts back by the delay
		 * at the frequency set by now. */
		m->pending = false;
		lfo->phase -= (m->startDelay * 2 * m->frequency) / m->sampleRate;
		lfo->phase -= 2 * floor((lfo->phase + 1) / 2);
	}
	m->carrier = parabolic_sine(ss_gs_lfo_process(lfo));
}
void ss_efx_ring_mod_clear(SS_EFXRingMod *m) {
	ss_gs_lfo_clear(&m->lfo);
	m->pending = true;
	m->carrier = 0;
}
