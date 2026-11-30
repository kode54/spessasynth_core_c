/*
 * rotary.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/rotary.ts.
 */
#include "rotary.h"
#include "../hardware.h"
#include "tremolo.h"

#define _USE_MATH_DEFINES
#include <math.h>

/* The horn crossover's analog form, expanded from the hardware coefficients. */
#define HORN_D2 (1 + SS_GS_ROTARY_HORN_A1 - SS_GS_ROTARY_HORN_A2)
#define HORN_D1 (2 + 2 * SS_GS_ROTARY_HORN_A2)
#define HORN_D0 (1 - SS_GS_ROTARY_HORN_A1 - SS_GS_ROTARY_HORN_A2)

static double horn_hz(void) {
	return (SS_GS_HARDWARE_RATE / M_PI) * atan(sqrt(HORN_D0 / HORN_D2));
}
static double horn_q(void) {
	return sqrt(HORN_D0 * HORN_D2) / HORN_D1;
}
static double horn_gain_coeff(void) {
	return 4 * SS_GS_ROTARY_HORN_B0 / HORN_D2;
}
static double drum_hz(void) {
	return (SS_GS_HARDWARE_RATE / M_PI) *
		atan((1 - SS_GS_ROTARY_DRUM_POLE) / (1 + SS_GS_ROTARY_DRUM_POLE));
}

/* Wraps a rotor phase to -1 to 1 (a turn is 2). */
static double wrap(double phase) {
	return phase >= 1 ? phase - 2 : phase < -1 ? phase + 2 : phase;
}

void ss_gs_rotary_init(SS_GSRotary *r, double sample_rate) {
	r->sample_rate = sample_rate;
	r->step = sample_rate / SS_GS_HARDWARE_RATE;
	/* Two more 32 kHz samples for the right side's lag and the interpolation. */
	ss_gs_delay_init(&r->horn_line, (unsigned)ceil((SS_GS_ROTARY_HORN_TAP_RIGHT + 2) * r->step));
	ss_gs_delay_init(&r->drum_line, (unsigned)ceil((SS_GS_ROTARY_DRUM_TAP_RIGHT + 2) * r->step));
	ss_gs_fo_init(&r->dc_blocker, sample_rate);
	ss_gs_fo_highpass(&r->dc_blocker, SS_GS_DC_BLOCKER_HZ);
	ss_efx_biquad_init(&r->horn_crossover, sample_rate);
	const double w = ss_gs_fo_prewarp(horn_hz(), sample_rate);
	ss_efx_biquad_analog(&r->horn_crossover, horn_gain_coeff(), 0, 0, 1, w / horn_q(), w * w);
	ss_gs_fo_init(&r->drum_crossover, sample_rate);
	ss_gs_fo_lowpass(&r->drum_crossover, drum_hz(), 1.0);
	r->horn_gain = r->drum_gain = 0;
	r->depth = 0;
	r->rest = 1;
	r->horn_target = r->drum_target = 0;
	r->horn_speed = r->drum_speed = 0;
	r->horn_ramp = r->drum_ramp = 0;
	r->horn_phase = r->drum_phase = 0;
	r->left = r->right = 0;
}

void ss_gs_rotary_free(SS_GSRotary *r) {
	ss_gs_delay_free(&r->horn_line);
	ss_gs_delay_free(&r->drum_line);
}

void ss_gs_rotary_set_rates(SS_GSRotary *r, double horn, double drum) {
	r->horn_target = horn;
	r->drum_target = drum;
}

void ss_gs_rotary_set_acceleration(SS_GSRotary *r, double horn_seconds, double drum_seconds) {
	/* The ramps' step per 32 kHz sample is 1 / (32000 x the time constant). */
	const double per_sample = SS_GS_HARDWARE_RATE / r->sample_rate;
	r->horn_ramp = 1 - pow(1 - 1 / (SS_GS_HARDWARE_RATE * horn_seconds), per_sample);
	r->drum_ramp = 1 - pow(1 - 1 / (SS_GS_HARDWARE_RATE * drum_seconds), per_sample);
}

void ss_gs_rotary_set_levels(SS_GSRotary *r, double horn, double drum) {
	r->horn_gain = horn;
	r->drum_gain = drum;
}

void ss_gs_rotary_set_separation(SS_GSRotary *r, double depth) {
	r->depth = depth;
	r->rest = ss_efx_tremolo_rest(depth);
}

void ss_gs_rotary_settle(SS_GSRotary *r) {
	r->horn_speed = r->horn_target;
	r->drum_speed = r->drum_target;
}

void ss_gs_rotary_process(SS_GSRotary *r, double x) {
	const SS_GSDelay *horn = &r->horn_line, *drum = &r->drum_line;
	const double step = r->step;
	const double u = 0.5 * ss_gs_fo_process(&r->dc_blocker, (float)x);
	ss_gs_delay_write(&r->horn_line, (float)(r->horn_gain * ss_efx_biquad_process(&r->horn_crossover, u)));
	ss_gs_delay_write(&r->drum_line, (float)(r->drum_gain * ss_gs_fo_process(&r->drum_crossover, (float)u)));

	r->horn_speed += r->horn_ramp * (r->horn_target - r->horn_speed);
	r->drum_speed += r->drum_ramp * (r->drum_target - r->drum_speed);
	const double horn_phase = r->horn_phase = wrap(r->horn_phase + 2 * r->horn_speed / r->sample_rate);
	const double drum_phase = r->drum_phase = wrap(r->drum_phase + 2 * r->drum_speed / r->sample_rate);
	/* The right side runs a 32 kHz sample behind: the phases of then, every
	 * read one sample later. */
	const double p = wrap(horn_phase - r->horn_speed / 16000.0);
	const double d = wrap(drum_phase - r->drum_speed / 16000.0);

	/* Microphone 1 hears the horn as the rotor phase says, microphone 2 half a
	 * turn later. */
	const double mic1 = (r->rest + r->depth * fabs(wrap(horn_phase + 0.5))) * 0.5 *
		(ss_gs_delay_read_grid(horn, SS_GS_ROTARY_HORN_SWING * horn_phase * horn_phase, step, 0) +
		 ss_gs_delay_read_grid(horn, SS_GS_ROTARY_HORN_TAP_LEFT, step, 0));
	const double later = wrap(p + 1);
	const double mic2 = (r->rest + r->depth * (1 - fabs(wrap(p + 0.5)))) * 0.5 *
		(ss_gs_delay_read_grid(horn, SS_GS_ROTARY_HORN_SWING * later * later + 1, step, 0) +
		 ss_gs_delay_read_grid(horn, SS_GS_ROTARY_HORN_TAP_RIGHT + 1, step, 0));
	const double drum_left = ss_gs_delay_read_grid(drum, SS_GS_ROTARY_DRUM_SWING * fabs(drum_phase), step, 0);
	const double drum_right = ss_gs_delay_read_grid(drum, SS_GS_ROTARY_DRUM_SWING * fabs(d) + 1, step, 0);
	r->left = (127.0 / 32.0) * mic1 -
		ss_gs_delay_read_grid(drum, SS_GS_ROTARY_DRUM_TAP_LEFT, step, 0) - 1.5 * drum_left;
	r->right = (127.0 / 32.0) * mic2 -
		ss_gs_delay_read_grid(drum, SS_GS_ROTARY_DRUM_TAP_RIGHT + 1, step, 0) - 1.5 * drum_right;
}

void ss_gs_rotary_clear(SS_GSRotary *r) {
	ss_gs_delay_clear(&r->horn_line);
	ss_gs_delay_clear(&r->drum_line);
	ss_gs_fo_clear(&r->dc_blocker);
	ss_efx_biquad_clear(&r->horn_crossover);
	ss_gs_fo_clear(&r->drum_crossover);
	r->horn_phase = r->drum_phase = 0;
	r->left = r->right = 0;
}
