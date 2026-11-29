/**
 * chorus.c
 * The default GS chorus, modeled on the Sound Canvas (as Sound Canvas VA
 * runs it). Port of upstream effects/gs/implementation/chorus.ts: a mono
 * input through a DC blocker and PRE-LPF into one delay line, read at two
 * places a triangle LFO moves in opposite directions. The first read is the
 * left output and the feedback, the second the right output. The reads
 * interpolate linearly between samples, like the Sound Canvas at 32 kHz.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#if __has_include(<spessasynth_core/spessasynth.h>)
#include <spessasynth_core/chorus.h>
#else
#include "spessasynth/synthesizer/dsp/chorus.h"
#endif
#include "dsp/blocks/delay_line.h"
#include "dsp/blocks/lfo.h"
#include "dsp/blocks/send_input.h"
#include "dsp/hardware.h"

/* CHORUS RATE to Hz: the LFO adds 64 x rate to a 24-bit phase every 32 kHz
 * sample (15.5 Hz at 127). */
#define RATE_HZ ((64.0 * SS_GS_HARDWARE_RATE) / 16777216.0)
#define DELAY_STEP 6.0 /* 32 kHz samples per step (23.8 ms at 127) */
#define DEPTH_STEP 5.0 /* 32 kHz samples per step, one step at 0 (20 ms at 127) */

typedef struct {
	unsigned char level, preLowpass, feedback, delay, rate, depth;
	unsigned char sendLevelToReverb, sendLevelToDelay;
} SS_ChorusParams;

struct SS_Chorus {
	SS_ChorusParams parameters;
	double sampleRate, step;
	SS_GSSend input;
	SS_GSLfo lfo;
	SS_GSDelay delay;
	double gain, reverbGain, delayGain, feedbackGain;
	double delaySamples, depthSamples;
	float feedbackSample;
	unsigned maxBufferSize;
};

SS_Chorus *ss_chorus_create(double sampleRate, int maxBufferSize) {
	SS_Chorus *c = (SS_Chorus *)calloc(1, sizeof(*c));
	if(!c) return NULL;
	c->sampleRate = sampleRate;
	c->step = sampleRate / SS_GS_HARDWARE_RATE;
	c->maxBufferSize = (unsigned)maxBufferSize;
	ss_gs_send_init(&c->input, sampleRate);
	ss_gs_lfo_init(&c->lfo, sampleRate);
	ss_gs_delay_init(&c->delay,
		(unsigned)ceil((127 * DELAY_STEP + 128 * DEPTH_STEP) * c->step) + 1);

	ss_chorus_reset(c);
	return c;
}

/* DefaultGSChorus.reset(): input send, LFO and modulated delay line go empty
 * (the chorus tail dies) and the parameter defaults are restored. */
void ss_chorus_reset(SS_Chorus *c) {
	if(!c) return;
	ss_chorus_clear(c);
	c->gain = 1;
	c->parameters.level = (unsigned char)SS_GS_LEVEL_UNITY;
	ss_chorus_set_pre_lowpass(c, 0);
	ss_chorus_set_feedback(c, 0);
	ss_chorus_set_delay(c, 0);
	ss_chorus_set_rate(c, 0);
	ss_chorus_set_depth(c, 0);
	ss_chorus_set_send_level_to_reverb(c, 0);
	ss_chorus_set_send_level_to_delay(c, 0);
}

void ss_chorus_clear(SS_Chorus *c) {
	if(!c) return;
	ss_gs_send_clear(&c->input);
	ss_gs_lfo_clear(&c->lfo);
	ss_gs_delay_clear(&c->delay);
	c->feedbackSample = 0;
}

void ss_chorus_free(SS_Chorus *c) {
	if(!c) return;
	ss_gs_delay_free(&c->delay);
	free(c);
}

void ss_chorus_set_level(SS_Chorus *c, unsigned char value) {
	if(!c) return;
	c->parameters.level = value;
	c->gain = (double)value / SS_GS_LEVEL_UNITY;
}
void ss_chorus_set_send_level_to_reverb(SS_Chorus *c, unsigned char value) {
	if(!c) return;
	c->parameters.sendLevelToReverb = value;
	c->reverbGain = (double)value / SS_GS_GAIN_SCALE;
}
void ss_chorus_set_send_level_to_delay(SS_Chorus *c, unsigned char value) {
	if(!c) return;
	c->parameters.sendLevelToDelay = value;
	c->delayGain = (double)value / SS_GS_GAIN_SCALE;
}
void ss_chorus_set_pre_lowpass(SS_Chorus *c, unsigned char value) {
	if(!c) return;
	c->parameters.preLowpass = value;
	ss_gs_send_pre_lp(&c->input, value);
}
void ss_chorus_set_depth(SS_Chorus *c, unsigned char value) {
	if(!c) return;
	c->parameters.depth = value;
	double v = value > 127 ? 127 : value;
	c->depthSamples = (v + 1) * DEPTH_STEP * c->step;
}
void ss_chorus_set_delay(SS_Chorus *c, unsigned char value) {
	if(!c) return;
	c->parameters.delay = value;
	double v = value > 127 ? 127 : value;
	c->delaySamples = v * DELAY_STEP * c->step;
}
void ss_chorus_set_feedback(SS_Chorus *c, unsigned char value) {
	if(!c) return;
	c->parameters.feedback = value;
	c->feedbackGain = (double)value / SS_GS_GAIN_SCALE;
}
void ss_chorus_set_rate(SS_Chorus *c, unsigned char value) {
	if(!c) return;
	c->parameters.rate = value;
	ss_gs_lfo_set_rate(&c->lfo, (double)value * RATE_HZ);
}

bool ss_chorus_has_delay_send(const SS_Chorus *c) {
	return c && c->delayGain > 0.0;
}

void ss_chorus_set_macro(SS_Chorus *c, unsigned char value) {
	if(!c) return;
	ss_chorus_set_level(c, 64);
	ss_chorus_set_pre_lowpass(c, 0);
	ss_chorus_set_delay(c, 127);
	ss_chorus_set_send_level_to_delay(c, 0);
	ss_chorus_set_send_level_to_reverb(c, 0);
	switch(value) {
		case 0: /* Chorus1 */
			ss_chorus_set_feedback(c, 0);
			ss_chorus_set_delay(c, 112);
			ss_chorus_set_rate(c, 3);
			ss_chorus_set_depth(c, 5);
			break;
		case 1: /* Chorus2 */
			ss_chorus_set_feedback(c, 5);
			ss_chorus_set_delay(c, 80);
			ss_chorus_set_rate(c, 9);
			ss_chorus_set_depth(c, 19);
			break;
		case 2: /* Chorus3 */
			ss_chorus_set_feedback(c, 8);
			ss_chorus_set_delay(c, 80);
			ss_chorus_set_rate(c, 3);
			ss_chorus_set_depth(c, 19);
			break;
		case 3: /* Chorus4 */
			ss_chorus_set_feedback(c, 16);
			ss_chorus_set_delay(c, 64);
			ss_chorus_set_rate(c, 9);
			ss_chorus_set_depth(c, 16);
			break;
		case 4: /* FbChorus */
			ss_chorus_set_feedback(c, 64);
			ss_chorus_set_delay(c, 127);
			ss_chorus_set_rate(c, 2);
			ss_chorus_set_depth(c, 24);
			break;
		case 5: /* Flanger */
			ss_chorus_set_feedback(c, 112);
			ss_chorus_set_delay(c, 127);
			ss_chorus_set_rate(c, 1);
			ss_chorus_set_depth(c, 5);
			break;
		case 6: /* SDelay */
			ss_chorus_set_feedback(c, 0);
			ss_chorus_set_delay(c, 127);
			ss_chorus_set_rate(c, 0);
			ss_chorus_set_depth(c, 127);
			break;
		case 7: /* SDelayFb */
			ss_chorus_set_feedback(c, 80);
			ss_chorus_set_delay(c, 127);
			ss_chorus_set_rate(c, 0);
			ss_chorus_set_depth(c, 127);
			break;
		default:
			return;
	}
}

void ss_chorus_process(SS_Chorus *c, const float *input,
                       float *outputL, float *outputR,
                       float *outputReverb, float *outputDelay,
                       int sample_count) {
	if(!c) return;
	const double gain = c->gain;
	const double reverbGain = c->reverbGain;
	const double delayGain = c->delayGain;
	const double feedbackGain = c->feedbackGain;
	const double delaySamples = c->delaySamples;
	const double depthSamples = c->depthSamples;
	float feedbackSample = c->feedbackSample;

	for(int i = 0; i < sample_count; i++) {
		/* The feedback does not pass through the input stage. */
		ss_gs_delay_write(&c->delay,
			ss_gs_send_process(&c->input, input[i]) + feedbackSample * (float)feedbackGain);

		/* Triangle LFO; the second read is half a cycle away. */
		const double triangle = fabs(ss_gs_lfo_process(&c->lfo));
		const float left = ss_gs_delay_read_linear(&c->delay, delaySamples + depthSamples * triangle);
		const float right = ss_gs_delay_read_linear(&c->delay, delaySamples + depthSamples * (1 - triangle));
		feedbackSample = left;

		outputL[i] += (float)(left * gain);
		outputR[i] += (float)(right * gain);
		/* The sends take both reads, before the level. */
		const double mono = (double)left + right;
		if(outputReverb) outputReverb[i] += (float)(mono * reverbGain);
		if(outputDelay) outputDelay[i] += (float)(mono * delayGain);
	}
	c->feedbackSample = feedbackSample;
}