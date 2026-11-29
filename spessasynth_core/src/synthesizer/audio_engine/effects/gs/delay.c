/**
 * delay.c
 * The default GS delay, modeled on the Sound Canvas (as Sound Canvas VA
 * runs it). Port of upstream effects/gs/implementation/delay.ts: a mono
 * input through a DC blocker and PRE-LPF into one delay line with three
 * taps. The center always feeds back at the center time (even at LEVEL
 * CENTER 0); the left and right taps follow the center time through their
 * ratios. The send to reverb takes the three taps before LEVEL.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#if __has_include(<spessasynth_core/spessasynth.h>)
#include <spessasynth_core/delay.h>
#else
#include "spessasynth/synthesizer/dsp/delay.h"
#endif
#include "dsp/blocks/delay_line.h"
#include "dsp/blocks/send_input.h"
#include "dsp/hardware.h"

/* SC-8850 manual p.236: DELAY TIME CENTER to ms segments. */
typedef struct { uint8_t start, end; double time_start, resolution; } TimeSegment;
static const TimeSegment TIME_SEGMENTS[] = {
	{ 0x01, 0x14, 0.1, 0.1 },
	{ 0x14, 0x23, 2.0, 0.2 },
	{ 0x23, 0x2d, 5.0, 0.5 },
	{ 0x2d, 0x37, 10.0, 1.0 },
	{ 0x37, 0x46, 20.0, 2.0 },
	{ 0x46, 0x50, 50.0, 5.0 },
	{ 0x50, 0x5a, 100.0, 10.0 },
	{ 0x5a, 0x69, 200.0, 20.0 },
	{ 0x69, 0x74, 500.0, 50.0 }
};
#define MAX_TIME_CENTER 0x73
#define MAX_DELAY_MS 1000.0
#define FEEDBACK_STEP (124.0 / 8192.0)
#define RATIO_STEP (1.0 / 24.0)

/* TIME_CENTER_MS[value], index 0 is the same 0.1 ms as 1. */
static double time_center_ms(int value) {
	if(value < 0) value = 0;
	if(value > MAX_TIME_CENTER) value = MAX_TIME_CENTER;
	double ms = 0.1;
	for(size_t i = 0; i < sizeof(TIME_SEGMENTS) / sizeof(TIME_SEGMENTS[0]); i++) {
		const TimeSegment *s = &TIME_SEGMENTS[i];
		if(value >= s->start && value < s->end) {
			ms = s->time_start + (value - s->start) * s->resolution;
			break;
		}
	}
	return ms;
}

typedef struct {
	unsigned char send_level_to_reverb, pre_lowpass, level_right, level;
	unsigned char level_center, level_left, feedback;
	unsigned char time_ratio_right, time_ratio_left, time_center;
} SS_DelayParams;

struct SS_Delay {
	SS_DelayParams parameters;
	double sample_rate;
	SS_GSSend input;
	SS_GSDelay line;
	double gain, reverb_gain, feedback_gain;
	double delay_center_ms;
	unsigned delay_center, delay_left, delay_right;
	double gain_center, gain_left, gain_right;
	float feedback_sample;
	int max_buffer_size;
};

static void delay_update_times(SS_Delay *d) {
	const double to_samples = d->sample_rate / 1000.0;
	const double center = d->delay_center_ms;
	const double left = fmin(MAX_DELAY_MS, center * (d->parameters.time_ratio_left * RATIO_STEP));
	const double right = fmin(MAX_DELAY_MS, center * (d->parameters.time_ratio_right * RATIO_STEP));
	long c = lround(center * to_samples); d->delay_center = c < 1 ? 1 : (unsigned)c;
	long l = lround(left * to_samples); d->delay_left = l < 1 ? 1 : (unsigned)l;
	long r = lround(right * to_samples); d->delay_right = r < 1 ? 1 : (unsigned)r;
}

static void delay_clear_line(SS_Delay *d) {
	ss_gs_delay_clear(&d->line);
	d->feedback_sample = 0;
}

SS_Delay *ss_delay_create(double sample_rate, int max_buffer_size) {
	SS_Delay *d = (SS_Delay *)calloc(1, sizeof(*d));
	if(!d) return NULL;
	d->sample_rate = sample_rate;
	d->max_buffer_size = max_buffer_size;
	ss_gs_send_init(&d->input, sample_rate);
	ss_gs_delay_init(&d->line, (unsigned)ceil(MAX_DELAY_MS * sample_rate / 1000.0));

	ss_delay_reset(d);
	return d;
}

/* DefaultGSDelay.reset(): input send and delay line go empty (the delay tail
 * dies) and the parameter defaults are restored. */
void ss_delay_reset(SS_Delay *d) {
	if(!d) return;
	ss_gs_send_clear(&d->input);
	delay_clear_line(d);
	d->gain = 1;
	d->parameters.level = (unsigned char)SS_GS_LEVEL_UNITY;
	ss_delay_set_pre_lowpass(d, 0);
	ss_delay_set_time_center(d, 97);
	ss_delay_set_time_ratio_left(d, 1);
	ss_delay_set_time_ratio_right(d, 1);
	ss_delay_set_level_center(d, 127);
	ss_delay_set_level_left(d, 0);
	ss_delay_set_level_right(d, 0);
	ss_delay_set_feedback(d, 80);
	ss_delay_set_send_level_to_reverb(d, 0);
}

void ss_delay_clear(SS_Delay *d) {
	if(!d) return;
	ss_gs_send_clear(&d->input);
	delay_clear_line(d);
}

void ss_delay_free(SS_Delay *d) {
	if(!d) return;
	ss_gs_delay_free(&d->line);
	free(d);
}

void ss_delay_set_level(SS_Delay *d, unsigned char value) {
	if(!d) return;
	d->parameters.level = value;
	d->gain = (double)value / SS_GS_LEVEL_UNITY;
}
void ss_delay_set_send_level_to_reverb(SS_Delay *d, unsigned char value) {
	if(!d) return;
	d->parameters.send_level_to_reverb = value;
	d->reverb_gain = (double)value / SS_GS_GAIN_SCALE;
}
void ss_delay_set_pre_lowpass(SS_Delay *d, unsigned char value) {
	if(!d) return;
	d->parameters.pre_lowpass = value;
	ss_gs_send_pre_lp(&d->input, value);
}
void ss_delay_set_level_center(SS_Delay *d, unsigned char value) {
	if(!d) return;
	d->parameters.level_center = value;
	d->gain_center = (double)value / SS_GS_GAIN_SCALE;
}
void ss_delay_set_level_left(SS_Delay *d, unsigned char value) {
	if(!d) return;
	d->parameters.level_left = value;
	d->gain_left = (double)value / SS_GS_GAIN_SCALE;
}
void ss_delay_set_level_right(SS_Delay *d, unsigned char value) {
	if(!d) return;
	d->parameters.level_right = value;
	d->gain_right = (double)value / SS_GS_GAIN_SCALE;
}
void ss_delay_set_feedback(SS_Delay *d, unsigned char value) {
	if(!d) return;
	d->parameters.feedback = value;
	/* 64 is no feedback; below it the phase is inverted. */
	d->feedback_gain = ((double)value - 64.0) * FEEDBACK_STEP;
}
void ss_delay_set_time_center(SS_Delay *d, unsigned char value) {
	if(!d) return;
	if(value != d->parameters.time_center) delay_clear_line(d);
	d->parameters.time_center = value;
	d->delay_center_ms = time_center_ms(value);
	delay_update_times(d);
}
void ss_delay_set_time_ratio_left(SS_Delay *d, unsigned char value) {
	if(!d) return;
	d->parameters.time_ratio_left = value;
	delay_update_times(d);
}
void ss_delay_set_time_ratio_right(SS_Delay *d, unsigned char value) {
	if(!d) return;
	d->parameters.time_ratio_right = value;
	delay_update_times(d);
}

void ss_delay_set_macro(SS_Delay *d, unsigned char value) {
	if(!d) return;
	/* SC-8850 manual page 85 */
	ss_delay_set_level(d, 64);
	ss_delay_set_pre_lowpass(d, 0);
	ss_delay_set_send_level_to_reverb(d, 0);
	ss_delay_set_level_right(d, 0);
	ss_delay_set_level_left(d, 0);
	ss_delay_set_level_center(d, 127);
	switch(value) {
		case 0: /* Delay1 */
			ss_delay_set_time_center(d, 97);
			ss_delay_set_time_ratio_right(d, 1);
			ss_delay_set_time_ratio_left(d, 1);
			ss_delay_set_feedback(d, 80);
			break;
		case 1: /* Delay2 */
			ss_delay_set_time_center(d, 106);
			ss_delay_set_time_ratio_right(d, 1);
			ss_delay_set_time_ratio_left(d, 1);
			ss_delay_set_feedback(d, 80);
			break;
		case 2: /* Delay3 */
			ss_delay_set_time_center(d, 115);
			ss_delay_set_time_ratio_right(d, 1);
			ss_delay_set_time_ratio_left(d, 1);
			ss_delay_set_feedback(d, 72);
			break;
		case 3: /* Delay4 */
			ss_delay_set_time_center(d, 83);
			ss_delay_set_time_ratio_right(d, 1);
			ss_delay_set_time_ratio_left(d, 1);
			ss_delay_set_feedback(d, 72);
			break;
		case 4: /* PanDelay1 */
			ss_delay_set_time_center(d, 105);
			ss_delay_set_time_ratio_left(d, 12);
			ss_delay_set_time_ratio_right(d, 24);
			ss_delay_set_level_center(d, 0);
			ss_delay_set_level_left(d, 125);
			ss_delay_set_level_right(d, 60);
			ss_delay_set_feedback(d, 74);
			break;
		case 5: /* PanDelay2 */
			ss_delay_set_time_center(d, 109);
			ss_delay_set_time_ratio_left(d, 12);
			ss_delay_set_time_ratio_right(d, 24);
			ss_delay_set_level_center(d, 0);
			ss_delay_set_level_left(d, 125);
			ss_delay_set_level_right(d, 60);
			ss_delay_set_feedback(d, 71);
			break;
		case 6: /* PanDelay3 */
			ss_delay_set_time_center(d, 115);
			ss_delay_set_time_ratio_left(d, 12);
			ss_delay_set_time_ratio_right(d, 24);
			ss_delay_set_level_center(d, 0);
			ss_delay_set_level_left(d, 120);
			ss_delay_set_level_right(d, 64);
			ss_delay_set_feedback(d, 73);
			break;
		case 7: /* PanDelay4 */
			ss_delay_set_time_center(d, 93);
			ss_delay_set_time_ratio_left(d, 12);
			ss_delay_set_time_ratio_right(d, 24);
			ss_delay_set_level_center(d, 0);
			ss_delay_set_level_left(d, 120);
			ss_delay_set_level_right(d, 64);
			ss_delay_set_feedback(d, 72);
			break;
		case 8: /* DelayToReverb */
			ss_delay_set_time_center(d, 109);
			ss_delay_set_time_ratio_left(d, 12);
			ss_delay_set_time_ratio_right(d, 24);
			ss_delay_set_level_center(d, 0);
			ss_delay_set_level_left(d, 114);
			ss_delay_set_level_right(d, 60);
			ss_delay_set_feedback(d, 61);
			ss_delay_set_send_level_to_reverb(d, 36);
			break;
		case 9: /* PanRepeat */
			ss_delay_set_time_center(d, 110);
			ss_delay_set_time_ratio_left(d, 21);
			ss_delay_set_time_ratio_right(d, 32);
			ss_delay_set_level_center(d, 97);
			ss_delay_set_level_left(d, 127);
			ss_delay_set_level_right(d, 67);
			ss_delay_set_feedback(d, 40);
			break;
		default:
			return;
	}
}

void ss_delay_process(SS_Delay *d, const float *input,
                      float *outputL, float *outputR, float *reverb,
                      int sample_count) {
	if(!d) return;
	const double gain = d->gain;
	const double reverb_gain = d->reverb_gain;
	const double feedback_gain = d->feedback_gain;
	const double gain_center = d->gain_center;
	const double gain_left = d->gain_left;
	const double gain_right = d->gain_right;
	const unsigned delay_center = d->delay_center;
	const unsigned delay_left = d->delay_left;
	const unsigned delay_right = d->delay_right;
	float feedback_sample = d->feedback_sample;

	for(int i = 0; i < sample_count; i++) {
		ss_gs_delay_write(&d->line,
			ss_gs_send_process(&d->input, input[i]) + feedback_sample * (float)feedback_gain);
		feedback_sample = ss_gs_delay_read(&d->line, delay_center);
		const double center = feedback_sample * gain_center;
		const double left = ss_gs_delay_read(&d->line, delay_left) * gain_left;
		const double right = ss_gs_delay_read(&d->line, delay_right) * gain_right;
		outputL[i] += (float)((left + center) * gain);
		outputR[i] += (float)((right + center) * gain);
		if(reverb) reverb[i] += (float)((left + right + center) * reverb_gain);
	}
	d->feedback_sample = feedback_sample;
}