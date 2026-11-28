/*
 * delay.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/delay.ts.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "delay.h"
#include "../hardware.h"

/* Each tap keeps four arrays of doubles: the read, the output, the target and
 * the one read before a change. */
#define TAP_ARRAYS 4

bool ss_gs_tap_delay_init(SS_GSTapDelay *d, double sample_rate, int tap_count,
                          double max_delay_ms) {
	memset(d, 0, sizeof(*d));
	d->tap_count = tap_count;
	d->step = sample_rate / SS_GS_HARDWARE_RATE;
	d->fading = true;
	/* Three more 32 kHz samples: the feedback read goes up to two samples
	 * further back, one of them before this sample's write. */
	ss_gs_delay_init(&d->line, (unsigned)ceil((max_delay_ms * sample_rate) / 1000 +
		3 * d->step));
	d->damp_taps = (SS_GSFirstOrder *)calloc((size_t)tap_count, sizeof(SS_GSFirstOrder));
	double *const mem = (double *)calloc((size_t)tap_count * TAP_ARRAYS, sizeof(double));
	if(!d->damp_taps || !mem) {
		free(d->damp_taps);
		ss_gs_delay_free(&d->line);
		memset(d, 0, sizeof(*d));
		return false;
	}
	for(int i = 0; i < TAP_ARRAYS; i++) {
		double *const a = mem + (size_t)i * tap_count;
		switch(i) {
		case 0: d->taps = a; break;
		case 1: d->targets = a; break;
		case 2: d->previous = a; break;
		default: d->output = a; break;
		}
	}
	ss_gs_fo_init(&d->dc_blocker, sample_rate);
	ss_gs_fo_highpass(&d->dc_blocker, SS_GS_DC_BLOCKER_HZ);
	for(int i = 0; i < tap_count; i++) ss_gs_fo_init(&d->damp_taps[i], sample_rate);
	ss_gs_fo_init(&d->damp_feedback, sample_rate);
	ss_gs_crossfade_init(&d->fade, sample_rate);
	return true;
}
void ss_gs_tap_delay_free(SS_GSTapDelay *d) {
	free(d->damp_taps);
	d->damp_taps = NULL;
	free(d->taps);
	d->taps = NULL;
	ss_gs_delay_free(&d->line);
}

void ss_gs_tap_delay_set_tap(SS_GSTapDelay *d, int tap, double ms) {
	const double samples = ms * 32;
	if(!d->fading) {
		d->taps[tap] = samples;
		d->targets[tap] = samples;
		return;
	}
	if(samples == d->targets[tap]) return;
	d->targets[tap] = samples;
	ss_gs_crossfade_request(&d->fade);
}
void ss_gs_tap_delay_set_crossfade(SS_GSTapDelay *d, bool on) { d->fading = on; }
void ss_gs_tap_delay_set_feedback_tap(SS_GSTapDelay *d, int tap) { d->feedback_tap = tap; }
void ss_gs_tap_delay_set_damp_taps(SS_GSTapDelay *d, bool on) { d->damped = on; }
void ss_gs_tap_delay_set_hf_damp(SS_GSTapDelay *d, double frequency) {
	const bool bypass = isinf(frequency);
	for(int i = 0; i < d->tap_count; i++) {
		if(bypass) ss_gs_fo_off(&d->damp_taps[i]);
		else ss_gs_fo_damp(&d->damp_taps[i], frequency);
	}
	if(bypass) ss_gs_fo_off(&d->damp_feedback);
	else ss_gs_fo_damp(&d->damp_feedback, frequency);
}

double ss_gs_tap_delay_feedback(SS_GSTapDelay *d, int samples) {
	/* Before the write, so one host sample less. */
	double y = ss_gs_delay_read_grid(&d->line, d->taps[d->feedback_tap] + samples,
		d->step, 1);
	if(d->fade.active) {
		const double old = ss_gs_delay_read_grid(&d->line,
			d->previous[d->feedback_tap] + samples, d->step, 1);
		y = old + d->fade.gain * (y - old);
	}
	return ss_gs_fo_process(&d->damp_feedback, y);
}

void ss_gs_tap_delay_process(SS_GSTapDelay *d, double x) {
	if(ss_gs_crossfade_tick(&d->fade)) {
		memcpy(d->previous, d->taps, (size_t)d->tap_count * sizeof(double));
		memcpy(d->taps, d->targets, (size_t)d->tap_count * sizeof(double));
	}
	ss_gs_delay_write(&d->line, ss_gs_fo_process(&d->dc_blocker, x));
	for(int i = 0; i < d->tap_count; i++) {
		double y = ss_gs_delay_read_grid(&d->line, d->taps[i], d->step, 0);
		if(d->fade.active) {
			const double old = ss_gs_delay_read_grid(&d->line, d->previous[i], d->step, 0);
			y = old + d->fade.gain * (y - old);
		}
		d->output[i] = d->damped ? ss_gs_fo_process(&d->damp_taps[i], y) : y;
	}
}

void ss_gs_tap_delay_clear(SS_GSTapDelay *d) {
	ss_gs_delay_clear(&d->line);
	ss_gs_fo_clear(&d->dc_blocker);
	for(int i = 0; i < d->tap_count; i++) ss_gs_fo_clear(&d->damp_taps[i]);
	ss_gs_fo_clear(&d->damp_feedback);
	ss_gs_crossfade_clear(&d->fade);
	memset(d->output, 0, (size_t)d->tap_count * sizeof(double));
}
