/*
 * positioner_3d.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/positioner_3d.ts.
 */
#include "positioner_3d.h"
#include "../hardware.h"

#include <math.h>

/* The 16 directions of the hardware, 12 degrees apart from behind (0) to the front (15).  Straight ahead (15) and behind (0): the far ear hears what the near ear hears. */
static const SS_GS_HRTFSet BREAKPOINTS[16] = {
	{ 0.7890625, 0.2421875, 0.046875, 0, 1, 0, 0, 0 },
	{ 0.8203125, 0.09375, 0.25, 0.3359375, 0.578125, 6, 0.015625, 4 },
	{ 0.859375, -0.015625, 0.375, 0.46875, 0.4140625, 12, 0.0234375, 7 },
	{ 0.921875, -0.1015625, 0.4453125, 0.5390625, 0.3125, 16, 0.0390625, 10 },
	{ 1.03125, -0.1875, 0.4765625, 0.6015625, 0.2265625, 19, 0.0546875, 13 },
	{ 1.15625, -0.2734375, 0.4765625, 0.65625, 0.15625, 19, 0.0703125, 16 },
	{ 1.3125, -0.3515625, 0.4296875, 0.703125, 0.1015625, 21, 0.0859375, 19 },
	{ 1.46875, -0.421875, 0.34375, 0.734375, 0.0625, 25, 0.1015625, 21 },
	{ 1.59375, -0.4609375, 0.234375, 0.7421875, 0.0390625, 28, 0.1171875, 21 },
	{ 1.625, -0.4765625, 0.15625, 0.734375, 0.03125, 29, 0.1328125, 19 },
	{ 1.625, -0.4765625, 0.1015625, 0.71875, 0.0390625, 27, 0.1484375, 16 },
	{ 1.59375, -0.4609375, 0.0546875, 0.6953125, 0.0390625, 25, 0.171875, 13 },
	{ 1.5, -0.421875, 0.03125, 0.6640625, 0.046875, 22, 0.2109375, 10 },
	{ 1.375, -0.3125, 0.015625, 0.59375, 0.0546875, 18, 0.28125, 7 },
	{ 1.1875, -0.1796875, 0.0078125, 0.3125, 0.0703125, 13, 0.546875, 4 },
	{ 1, 0, 0, 0, 1, 0, 0, 0 }
};

/* A Manual azimuth change crossfades over 46 32 kHz samples (1.44 ms). */
#define MANUAL_FADE (46.0 / SS_GS_HARDWARE_RATE)

static SS_GS_HRTFSet direction_at(double position) {
	return BREAKPOINTS[(int)floor(fabs(position) * 15 + 0.5)];
}

static bool crosses(SS_GS_Positioner3D *p, double a, double b) {
	/* The distance to the target ahead of the turning, over the wrap. */
	double ahead = (p->increment < 0 ? a - p->target : p->target - a);
	ahead = fmod(ahead, 2.0);
	if(ahead < 0) ahead += 2.0;
	return ahead <= fabs(b - a);
}

static void mix_moving(SS_GS_Positioner3D *p) {
	const double level = fabs(p->position) * 15;
	const int segment = (int)fmin(14, floor(level));
	const double into = level - segment;
	/* The magnitude grows when the position moves away from 0 (toward the front). */
	const bool rising = (p->position == 0 ? 1 : (p->position > 0 ? 1 : -1)) * p->increment > 0;
	if(rising) {
		ss_gs_hrtf_pair_set_sets(&p->pair, BREAKPOINTS[segment + 1], BREAKPOINTS[segment],
			fmin(1.0, 2 * into));
	} else {
		ss_gs_hrtf_pair_set_sets(&p->pair, BREAKPOINTS[segment], BREAKPOINTS[segment + 1],
			fmin(1.0, 2 * (1 - into)));
	}
}

void ss_gs_positioner_3d_init(SS_GS_Positioner3D *p, double sample_rate) {
	p->sample_rate = sample_rate;
	p->position = p->target = p->increment = 0;
	p->turning = p->moving = false;
	p->from = p->to = BREAKPOINTS[15];
	p->fade = 1;
	p->fade_step = 1.0 / (MANUAL_FADE * sample_rate);
	ss_gs_hrtf_pair_init(&p->pair, sample_rate, BREAKPOINTS[15]);
	p->left = p->right = 0;
}

void ss_gs_positioner_3d_set_azimuth(SS_GS_Positioner3D *p, double degrees, bool jump) {
	/* The front is -1 (the wrap's end), the right side positive. */
	const double target = (degrees > 0 ? 1 : -1) * (1 - fabs(degrees) / 180.0);
	if(!jump && target == p->target) return;
	p->target = target;
	if(jump) {
		p->position = target;
		p->from = p->to = direction_at(target);
		p->fade = 1;
	} else if(!p->turning && !p->moving) {
		/* A Manual change: crossfade from the nearer end of a running fade. */
		p->from = p->fade < 0.5 ? p->from : p->to;
		p->to = direction_at(target);
		p->position = target;
		p->fade = 0;
	}
}

void ss_gs_positioner_3d_set_speed(SS_GS_Positioner3D *p, double hz, bool clockwise) {
	/* The phase moves by 2 per turn, clockwise makes it smaller. */
	p->increment = ((clockwise ? -2 : 2) * hz) / p->sample_rate;
}

void ss_gs_positioner_3d_set_turning(SS_GS_Positioner3D *p, bool on) {
	p->turning = on;
	if(on) p->moving = true;
}

void ss_gs_positioner_3d_process(SS_GS_Positioner3D *p, double x) {
	if(p->moving) {
		double next = p->position + p->increment;
		/* Turned off, it stops where it passes the azimuth. */
		if(!p->turning && crosses(p, p->position, next)) {
			next = p->target;
			p->moving = false;
			/* The azimuth may have changed while turning, so the still set is the one at the stop. */
			p->from = p->to = direction_at(next);
			p->fade = 1;
		}
		p->position = next >= 1 ? next - 2 : next < -1 ? next + 2 : next;
		mix_moving(p);
	} else if(p->fade < 1) {
		p->fade = fmin(1.0, p->fade + p->fade_step);
		ss_gs_hrtf_pair_set_sets(&p->pair, p->to, p->from, p->fade);
	} else {
		ss_gs_hrtf_pair_set_sets(&p->pair, p->to, p->to, 1);
	}
	ss_gs_hrtf_pair_process(&p->pair, x);
	/* The near ear is on the side of the source. */
	if(p->position < 0) {
		p->left = p->pair.near;
		p->right = p->pair.far;
	} else {
		p->left = p->pair.far;
		p->right = p->pair.near;
	}
}

void ss_gs_positioner_3d_clear(SS_GS_Positioner3D *p) {
	ss_gs_hrtf_pair_clear(&p->pair);
	p->left = p->right = 0;
}

void ss_gs_positioner_3d_free(SS_GS_Positioner3D *p) {
	ss_gs_hrtf_pair_free(&p->pair);
}
