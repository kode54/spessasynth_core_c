/*
 * modulated_delay.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/modulated_delay.ts.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "modulated_delay.h"
#include "../hardware.h"

/* Each read keeps eleven arrays of `reads` doubles. */
#define DELAY_ARRAYS 11

bool ss_gs_mod_delay_init(SS_GSModulatedDelay *m, double sample_rate,
                          double max_delay_ms, int reads) {
	memset(m, 0, sizeof(*m));
	m->reads = reads;
	m->step = sample_rate / SS_GS_HARDWARE_RATE;
	m->step_smoothing = 1 - pow(SS_GS_STEP_POLE, 1 / m->step);
	m->smoothing = 1;
	/* Two more 32 kHz samples for the feedback's points. */
	ss_gs_delay_init(&m->line, (unsigned)ceil((max_delay_ms * sample_rate) / 1000 +
		2 * m->step));
	ss_gs_fo_init(&m->dc_blocker, sample_rate);
	ss_gs_fo_highpass(&m->dc_blocker, SS_GS_DC_BLOCKER_HZ);
	ss_gs_fo_init(&m->tone, sample_rate);
	ss_gs_crossfade_init(&m->fade, sample_rate);
	double *const mem = (double *)calloc((size_t)reads * DELAY_ARRAYS, sizeof(double));
	if(!mem) {
		ss_gs_delay_free(&m->line);
		return false;
	}
	for(int i = 0; i < DELAY_ARRAYS; i++) {
		double *const a = mem + (size_t)i * reads;
		switch(i) {
		case 0: m->pre_delays = a; break;
		case 1: m->swings = a; break;
		case 2: m->target_pre_delays = a; break;
		case 3: m->target_swings = a; break;
		case 4: m->previous_pre_delays = a; break;
		case 5: m->previous_swings = a; break;
		case 6: m->offsets = a; break;
		case 7: m->delays = a; break;
		case 8: m->previous_delays = a; break;
		case 9: m->smoothed = a; break;
		default: m->output = a; break;
		}
	}
	return true;
}
void ss_gs_mod_delay_free(SS_GSModulatedDelay *m) {
	free(m->pre_delays);
	m->pre_delays = NULL;
	ss_gs_delay_free(&m->line);
}
void ss_gs_mod_delay_set_curve(SS_GSModulatedDelay *m, bool flanger) {
	m->flanger = flanger;
}
void ss_gs_mod_delay_set_dc_blocker(SS_GSModulatedDelay *m, bool on) {
	if(on) ss_gs_fo_highpass(&m->dc_blocker, SS_GS_DC_BLOCKER_HZ);
	else ss_gs_fo_off(&m->dc_blocker);
}
void ss_gs_mod_delay_set_step_smoothing(SS_GSModulatedDelay *m, bool smooth) {
	m->smoothing = smooth ? m->step_smoothing : 1;
}
void ss_gs_mod_delay_set_pre_delay(SS_GSModulatedDelay *m, int read, double ms) {
	if(ms * 32 == m->target_pre_delays[read]) return;
	m->target_pre_delays[read] = ms * 32;
	ss_gs_crossfade_request(&m->fade);
}
void ss_gs_mod_delay_set_depth(SS_GSModulatedDelay *m, int read, double ms) {
	if(ms * 32 == m->target_swings[read]) return;
	m->target_swings[read] = ms * 32;
	ss_gs_crossfade_request(&m->fade);
}
void ss_gs_mod_delay_set_phase(SS_GSModulatedDelay *m, int read, double degrees) {
	m->offsets[read] = degrees / 180;
}
void ss_gs_mod_delay_set_feedback(SS_GSModulatedDelay *m, double gain) {
	m->feedback = gain;
}
void ss_gs_mod_delay_process(SS_GSModulatedDelay *m, double x, double phase) {
	const int reads = m->reads;
	if(ss_gs_crossfade_tick(&m->fade)) {
		memcpy(m->previous_pre_delays, m->pre_delays, (size_t)reads * sizeof(double));
		memcpy(m->previous_swings, m->swings, (size_t)reads * sizeof(double));
		memcpy(m->pre_delays, m->target_pre_delays, (size_t)reads * sizeof(double));
		memcpy(m->swings, m->target_swings, (size_t)reads * sizeof(double));
	}
	const double smoothing = m->smoothing;
	for(int i = 0; i < reads; i++) {
		double p = phase + m->offsets[i];
		if(p >= 1) p -= 2;
		double t = (m->smoothed[i] += smoothing * (fabs(p) - m->smoothed[i]));
		if(m->flanger) t *= t;
		m->delays[i] = m->pre_delays[i] + m->swings[i] * t;
		m->previous_delays[i] = m->previous_pre_delays[i] + m->previous_swings[i] * t;
	}
	if(m->feedback != 0) {
		/* The feedback is read before the write, so one host sample less. */
		double y = ss_gs_delay_read_grid(&m->line, m->delays[0] + 1, m->step, 1);
		if(m->fade.active) {
			const double old = ss_gs_delay_read_grid(&m->line, m->previous_delays[0] + 1,
				m->step, 1);
			y = old + m->fade.gain * (y - old);
		}
		x += m->feedback * y;
	}
	ss_gs_delay_write(&m->line, ss_gs_fo_process(&m->tone,
		ss_gs_fo_process(&m->dc_blocker, (float)x)));
	for(int i = 0; i < reads; i++) {
		double y = ss_gs_delay_read_grid(&m->line, m->delays[i], m->step, 0);
		if(m->fade.active) {
			const double old = ss_gs_delay_read_grid(&m->line, m->previous_delays[i],
				m->step, 0);
			y = old + m->fade.gain * (y - old);
		}
		m->output[i] = y;
	}
}
void ss_gs_mod_delay_clear(SS_GSModulatedDelay *m) {
	ss_gs_delay_clear(&m->line);
	ss_gs_fo_clear(&m->dc_blocker);
	ss_gs_fo_clear(&m->tone);
	memset(m->output, 0, (size_t)m->reads * sizeof(double));
	memset(m->smoothed, 0, (size_t)m->reads * sizeof(double));
	ss_gs_crossfade_clear(&m->fade);
}
