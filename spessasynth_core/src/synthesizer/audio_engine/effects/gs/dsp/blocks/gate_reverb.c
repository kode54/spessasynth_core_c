/*
 * gate_reverb.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/gate_reverb.ts.
 */

#include "gate_reverb.h"

#include <math.h>
#include <string.h>

#include "../hardware.h"

/* The diffuser's allpasses in 32 kHz samples (the Reverb's Stage lengths, all
 * four allpasses here). */
#define GATE_DIFFUSER { 917, 377, 110, 76 }
static const int DIFFUSER[4] = GATE_DIFFUSER;

/* The diffuser's allpass gain. */
#define GATE_ALLPASS (77.0 / 128.0)

/* Where the taps sit along the gate time, shortest first.  The hardware
 * rounds each to a whole 32 kHz sample, which reproduces its tap table
 * exactly. */
static const double TAPS_LEFT[12] = {
	0.000212, 0.142675, 0.237933, 0.291515, 0.377206, 0.450139,
	0.52711, 0.618966, 0.664044, 0.780565, 0.88433, 1
};
static const double TAPS_RIGHT[12] = {
	0.000212, 0.149053, 0.236019, 0.302147, 0.3570062, 0.448864,
	0.538167, 0.614715, 0.66362, 0.789071, 0.882628, 1
};

/* The right taps start 3.625 ms (116 samples) later. */
#define RIGHT_OFFSET 116

/* The tap gains per type (over 128, left then right, shortest tap first):
 * Normal, Reverse (rising), Sweep 1 (left rising, right falling) and Sweep 2
 * (the mirror image).  Held scaled by 128; the process divides, exact for
 * every whole gain. */
static const int PATTERNS[4][24] = {
	{
		64, 64, 64, 64, 64, 64, 64, 64, 64, 64, 64, 64,
		64, 64, 64, 64, 64, 64, 64, 64, 64, 64, 64, 64
	},
	{
		4, 5, 7, 10, 14, 19, 24, 30, 37, 45, 54, 64,
		4, 5, 7, 10, 14, 19, 24, 30, 37, 45, 54, 64
	},
	{
		0, 11, 23, 34, 46, 58, 69, 81, 93, 104, 116, 127,
		127, 116, 104, 93, 81, 69, 58, 46, 34, 23, 11, 0
	},
	{
		127, 116, 104, 93, 81, 69, 58, 46, 34, 23, 11, 0,
		0, 11, 23, 34, 46, 58, 69, 81, 93, 104, 116, 127
	}
};

/* The longest read of the gate line in 32 kHz samples: the longest pre delay
 * and the right side's last tap at 500 ms. */
#define GATE_LONGEST (3200 + RIGHT_OFFSET + 16000)

/* Places the taps for the pre delay and the gate time. */
static void gate_place(SS_GSGateReverb *g) {
	for(int i = 0; i < 12; i++) {
		/* The left taps read one 32 kHz sample earlier than the program's. */
		const double left = g->preDelay + floor(TAPS_LEFT[i] * g->gateTime + 0.5) - 1;
		const double right = g->preDelay + RIGHT_OFFSET
			+ floor(TAPS_RIGHT[i] * g->gateTime + 0.5);
		g->targetsLeft[i] = left < 0 ? 0 : left * g->step;
		g->targetsRight[i] = right < 0 ? 0 : right * g->step;
	}
	ss_gs_crossfade_request(&g->fade);
}

void ss_gs_gate_reverb_init(SS_GSGateReverb *g, double sample_rate) {
	g->step = sample_rate / SS_GS_HARDWARE_RATE;
	ss_gs_fo_init(&g->dcBlocker, sample_rate);
	ss_gs_fo_highpass(&g->dcBlocker, SS_GS_DC_BLOCKER_HZ);
	for(int k = 0; k < 4; k++)
		ss_gs_delay_init(&g->diffuser[k], (unsigned)ceil(DIFFUSER[k] * g->step));
	ss_gs_delay_init(&g->line, (unsigned)ceil(GATE_LONGEST * g->step));
	ss_gs_crossfade_init(&g->fade, sample_rate);
	g->gains = PATTERNS[0];
	g->preDelay = g->gateTime = 0;
	g->left = g->right = 0;
	gate_place(g);
}

void ss_gs_gate_reverb_free(SS_GSGateReverb *g) {
	for(int k = 0; k < 4; k++) ss_gs_delay_free(&g->diffuser[k]);
	ss_gs_delay_free(&g->line);
}

void ss_gs_gate_reverb_set_pattern(SS_GSGateReverb *g, int pattern) {
	g->gains = PATTERNS[pattern];
}

void ss_gs_gate_reverb_set_pre_delay(SS_GSGateReverb *g, double ms) {
	if(ms * 32 == g->preDelay) return;
	g->preDelay = ms * 32;
	gate_place(g);
}

void ss_gs_gate_reverb_set_gate_time(SS_GSGateReverb *g, double ms) {
	if(ms * 32 == g->gateTime) return;
	g->gateTime = ms * 32;
	gate_place(g);
}

void ss_gs_gate_reverb_process(SS_GSGateReverb *g, double x) {
	if(ss_gs_crossfade_tick(&g->fade)) {
		memcpy(g->previousLeft, g->delaysLeft, sizeof(g->delaysLeft));
		memcpy(g->previousRight, g->delaysRight, sizeof(g->delaysRight));
		memcpy(g->delaysLeft, g->targetsLeft, sizeof(g->delaysLeft));
		memcpy(g->delaysRight, g->targetsRight, sizeof(g->delaysRight));
	}
	const double step = g->step;
	double v = ss_gs_fo_process(&g->dcBlocker, (float)x);
	for(int k = 0; k < 4; k++) {
		/* The allpass: w = x - g w[n-N], y = w[n-N] + g w. */
		const double d = ss_gs_delay_read_sinc(&g->diffuser[k], DIFFUSER[k] * step - 1);
		const double w = v - GATE_ALLPASS * d;
		ss_gs_delay_write(&g->diffuser[k], (float)w);
		v = d + GATE_ALLPASS * w;
	}
	ss_gs_delay_write(&g->line, (float)v);
	double left = 0, right = 0;
	for(int i = 0; i < 12; i++) {
		left += ((double)g->gains[i] / 128.0) * ss_gs_delay_read_sinc(&g->line, g->delaysLeft[i]);
		right += ((double)g->gains[i + 12] / 128.0) * ss_gs_delay_read_sinc(&g->line, g->delaysRight[i]);
	}
	if(g->fade.active) {
		double oldLeft = 0, oldRight = 0;
		for(int i = 0; i < 12; i++) {
			oldLeft += ((double)g->gains[i] / 128.0) * ss_gs_delay_read_sinc(&g->line, g->previousLeft[i]);
			oldRight += ((double)g->gains[i + 12] / 128.0) * ss_gs_delay_read_sinc(&g->line, g->previousRight[i]);
		}
		left = oldLeft + g->fade.gain * (left - oldLeft);
		right = oldRight + g->fade.gain * (right - oldRight);
	}
	g->left = left;
	g->right = right;
}

void ss_gs_gate_reverb_clear(SS_GSGateReverb *g) {
	ss_gs_fo_clear(&g->dcBlocker);
	for(int k = 0; k < 4; k++) ss_gs_delay_clear(&g->diffuser[k]);
	ss_gs_delay_clear(&g->line);
	ss_gs_crossfade_clear(&g->fade);
	g->left = g->right = 0;
}
