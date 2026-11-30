/*
 * pitch_shifter.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/pitch_shifter.ts.
 */

#include "pitch_shifter.h"

#include <math.h>
#include <string.h>

#include "../hardware.h"

/* The longest window (mode 4) in ms. */
#define MAX_WINDOW_MS 256.0

/* The reads of a voice: two grid reads half a window apart, mixed by a
 * triangle of the window position (0 where the phase jumps). */
static double ss_ps_voice(const SS_GSPitchShifter *p, unsigned v, double phase,
	double window, double pre_delay, int offset) {
	const double other = phase < 0.5 ? phase + 0.5 : phase - 0.5;
	const double gain = 1.0 - fabs(2.0 * phase - 1.0);
	const double a = ss_gs_delay_read_grid(&p->line,
		pre_delay + window * phase, p->step, offset);
	const double b = ss_gs_delay_read_grid(&p->line,
		pre_delay + window * other, p->step, offset);
	return gain * a + (1.0 - gain) * b;
}

/* A voice's reads, crossfaded from the previous pre delay while it changes.
 * shift is 32 kHz samples added to the pre delay, offset host samples taken
 * off the reads (1 for a read before the write). */
static double ps_read(const SS_GSPitchShifter *p, unsigned v, double phase,
	int shift, int offset) {
	const double window = p->windows[v];
	const double y = ss_ps_voice(p, v, phase, window,
		p->preDelays[v] + (double)shift, offset);
	if(!p->fade.active) return y;
	const double old = ss_ps_voice(p, v, phase, window,
		p->previousPreDelays[v] + (double)shift, offset);
	return old + p->fade.gain * (y - old);
}

void ss_gs_pitch_shifter_init(SS_GSPitchShifter *p, double sample_rate,
	unsigned voices) {
	p->step = sample_rate / SS_GS_HARDWARE_RATE;
	/* 100 ms of pre delay plus the window, read past 256 ms too (SC-VA wraps
	 * there). */
	const unsigned len = (unsigned)ceil(
		(100.0 + MAX_WINDOW_MS) * sample_rate / 1000.0 + 3.0 * p->step);
	ss_gs_delay_init(&p->line, len);
	ss_gs_fo_init(&p->dcBlocker, sample_rate);
	ss_gs_fo_highpass(&p->dcBlocker, SS_GS_DC_BLOCKER_HZ);
	ss_gs_crossfade_init(&p->fade, sample_rate);
	p->feedback = 0;
	p->voices = voices;
	ss_gs_pitch_shifter_clear(p);
}

void ss_gs_pitch_shifter_free(SS_GSPitchShifter *p) {
	ss_gs_delay_free(&p->line);
}

void ss_gs_pitch_shifter_set_voice(SS_GSPitchShifter *p, unsigned voice,
	double ratio, double window) {
	p->windows[voice] = window * 32.0;
	p->increments[voice] = (1.0 - ratio) / (window * 32.0 * p->step);
}

void ss_gs_pitch_shifter_set_pre_delay(SS_GSPitchShifter *p, unsigned voice,
	double ms) {
	if(ms * 32.0 == p->targetPreDelays[voice]) return;
	p->targetPreDelays[voice] = ms * 32.0;
	ss_gs_crossfade_request(&p->fade);
}

void ss_gs_pitch_shifter_set_feedback(SS_GSPitchShifter *p, double gain) {
	p->feedback = gain;
}

void ss_gs_pitch_shifter_process(SS_GSPitchShifter *p, double x) {
	if(ss_gs_crossfade_tick(&p->fade)) {
		memcpy(p->previousPreDelays, p->preDelays, sizeof(p->preDelays));
		memcpy(p->preDelays, p->targetPreDelays, sizeof(p->preDelays));
	}
	for(unsigned v = 0; v < p->voices; v++) {
		double phase = p->phases[v] + p->increments[v];
		phase -= floor(phase);
		p->phases[v] = phase;
	}
	if(p->feedback != 0) {
		/* The output of one 32 kHz sample ago, at the window position then.
		 * It is read before the write, so one host sample less, and the loop
		 * runs in the line's own time. */
		double phase = p->phases[0] - p->increments[0] * p->step;
		phase -= floor(phase);
		x += p->feedback * ps_read(p, 0, phase, 1, 1);
	}
	ss_gs_delay_write(&p->line, ss_gs_fo_process(&p->dcBlocker, (float)x));
	for(unsigned v = 0; v < p->voices; v++) {
		p->output[v] = ps_read(p, v, p->phases[v], 0, 0);
		/* The output of one 32 kHz sample later, so the window position then
		 * too. */
		double ahead = p->phases[v] + p->increments[v] * p->step;
		ahead -= floor(ahead);
		p->early[v] = ps_read(p, v, ahead, -1, 0);
	}
}

void ss_gs_pitch_shifter_clear(SS_GSPitchShifter *p) {
	ss_gs_delay_clear(&p->line);
	ss_gs_fo_clear(&p->dcBlocker);
	/* Both reads start mid-way, the first at the top of its triangle. */
	p->phases[0] = p->phases[1] = 0.5;
	p->output[0] = p->output[1] = 0;
	p->early[0] = p->early[1] = 0;
	ss_gs_crossfade_clear(&p->fade);
}
