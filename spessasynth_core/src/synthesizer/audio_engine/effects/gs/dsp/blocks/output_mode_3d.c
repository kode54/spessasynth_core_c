/*
 * output_mode_3d.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/output_mode_3d.ts.
 */
#include "output_mode_3d.h"
#include "../hardware.h"

#include <math.h>

/* The speaker gain of the network, and how long the speaker/phones switch ramps (in seconds). */
#define SPEAKER 0.921875
#define RAMP 0.04

void ss_gs_output_mode_3d_init(SS_GS_OutputMode3D *o, double sample_rate, double numerator, bool ramped) {
	o->step = sample_rate / SS_GS_HARDWARE_RATE;
	o->numerator = numerator;
	o->ramped = ramped;
	o->ramp_step = SPEAKER / (RAMP * sample_rate);
	ss_gs_delay_init(&o->ear1, (unsigned)ceil(numerator * o->step) + 4);
	ss_gs_delay_init(&o->ear2, (unsigned)ceil(numerator * o->step) + 4);
	ss_gs_delay_init(&o->shuffled1, (unsigned)ceil(7 * o->step) + 4);
	ss_gs_delay_init(&o->shuffled2, (unsigned)ceil(7 * o->step) + 4);
	o->gain = o->target = SPEAKER;
	o->left = o->right = 0;
}

void ss_gs_output_mode_3d_set_phones(SS_GS_OutputMode3D *o, bool phones) {
	o->target = phones ? 0 : SPEAKER;
	if(!o->ramped) o->gain = o->target;
}

void ss_gs_output_mode_3d_settle(SS_GS_OutputMode3D *o) {
	o->gain = o->target;
}

static double shuffle(SS_GS_OutputMode3D *o, SS_GSDelay *ear, SS_GSDelay *shuffled) {
	const double step = o->step;
	return 0.1015625 * ss_gs_delay_read(ear, 0) -
	       0.015625 * ss_gs_delay_read_lagrange(ear, o->numerator * step) +
	       0.53125 * ss_gs_delay_read_lagrange(shuffled, step - 1) +
	       0.3828125 * ss_gs_delay_read_lagrange(shuffled, 7 * step - 1);
}

void ss_gs_output_mode_3d_process(SS_GS_OutputMode3D *o, double e1, double e2) {
	if(o->gain != o->target) {
		o->gain = o->gain < o->target
			? fmin(o->target, o->gain + o->ramp_step)
			: fmax(o->target, o->gain - o->ramp_step);
	}
	ss_gs_delay_write(&o->ear1, (float)e1);
	ss_gs_delay_write(&o->ear2, (float)e2);
	const double t1 = shuffle(o, &o->ear1, &o->shuffled1);
	const double t2 = shuffle(o, &o->ear2, &o->shuffled2);
	ss_gs_delay_write(&o->shuffled1, (float)t1);
	ss_gs_delay_write(&o->shuffled2, (float)t2);
	const double side =
		4 * o->gain *
		(ss_gs_delay_read_lagrange(&o->shuffled1, 7 * o->step) -
		 ss_gs_delay_read_lagrange(&o->shuffled2, 7 * o->step));
	o->left = e1 + side;
	o->right = e2 - side;
}

void ss_gs_output_mode_3d_clear(SS_GS_OutputMode3D *o) {
	ss_gs_delay_clear(&o->ear1);
	ss_gs_delay_clear(&o->ear2);
	ss_gs_delay_clear(&o->shuffled1);
	ss_gs_delay_clear(&o->shuffled2);
	o->left = o->right = 0;
}

void ss_gs_output_mode_3d_free(SS_GS_OutputMode3D *o) {
	ss_gs_delay_free(&o->ear1);
	ss_gs_delay_free(&o->ear2);
	ss_gs_delay_free(&o->shuffled1);
	ss_gs_delay_free(&o->shuffled2);
}
