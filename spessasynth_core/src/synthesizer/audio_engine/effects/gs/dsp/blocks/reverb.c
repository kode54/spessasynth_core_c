/*
 * reverb.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/reverb.ts.
 */

#include "reverb.h"

#include <math.h>

#include "../hardware.h"

#define RVB_LOOKAHEAD 8
#define RVB_ALLPASS 0.5
/* The pre delay line's write gain. */
#define RVB_PRE_GAIN ((127.0 / 128.0) * (127.0 / 128.0))

/* The longest delay any character reads from each line, 32 kHz samples (the
 * pre delay up to 100 ms with the Room diffuser's delay). */
static const int LINE_LENGTHS[SS_RVB_LINE_COUNT] = {
	4552, 917, 377, 216, 993, 1913, 813, 3338, 1228, 2948, 1545, 2248
};

/* Room, Stage and Hall.  The "1" and "2" types of each differ only in the
 * input low pass. */
static const SS_GSReverbCharacter CHARACTERS[3] = {
	{
		0.125, 0.617919921875,
		{ 323, 238, 142, 1 },
		{ 245, 826, 505, 1694 }, { 266, 894, 466, 1564 },
		{
			{ SS_RVB_DIFF3, 142 }, { SS_RVB_L_SEG2, 941 },
			{ SS_RVB_R_SEG1, 149 }, { SS_RVB_R_SEG2, 260 }
		},
		{
			{ SS_RVB_DIFF3, 142 }, { SS_RVB_L_SEG2, 282 },
			{ SS_RVB_R_SEG1, 496 }, { SS_RVB_R_SEG2, 868 }
		}
	},
	{
		0.25, 0.617919921875,
		{ 917, 377, 110, 76 },
		{ 665, 1913, 813, 2339 }, { 742, 2136, 781, 2248 },
		{
			{ SS_RVB_L_SEG1, 477 }, { SS_RVB_L_SEG2, 584 },
			{ SS_RVB_R_SEG1, 533 }, { SS_RVB_R_SEG2, 561 }
		},
		{
			{ SS_RVB_L_SEG1, 1549 }, { SS_RVB_L_SEG2, 1894 },
			{ SS_RVB_R_SEG1, 1729 }, { SS_RVB_R_SEG2, 1820 }
		}
	},
	{
		0.125, 0.5489501953125,
		{ 523, 339, 216, 1351 },
		{ 993, 1536, 635, 3338 }, { 1228, 2948, 1545, 1352 },
		{
			{ SS_RVB_L_SEG1, 1106 }, { SS_RVB_L_SEG2, 2314 },
			{ SS_RVB_R_AP2, 777 }, { SS_RVB_R_SEG2, 1721 }
		},
		{
			{ SS_RVB_L_AP2, 205 }, { SS_RVB_L_SEG2, 2969 },
			{ SS_RVB_R_SEG2, 1403 }, { SS_RVB_R_SEG2, 983 }
		}
	}
};

void ss_gs_reverb_init(SS_GSReverb *r, double sample_rate) {
	r->step = sample_rate / SS_GS_HARDWARE_RATE;
	for(int i = 0; i < SS_RVB_LINE_COUNT; i++)
		ss_gs_delay_init(&r->lines[i], (unsigned)ceil(LINE_LENGTHS[i] * r->step) + RVB_LOOKAHEAD);
	ss_gs_fo_init(&r->dcBlocker, sample_rate);
	ss_gs_fo_highpass(&r->dcBlocker, SS_GS_DC_BLOCKER_HZ);
	ss_gs_fo_init(&r->inputLowPass, sample_rate);
	ss_gs_fo_init(&r->dampLeft, sample_rate);
	ss_gs_fo_init(&r->dampRight, sample_rate);
	ss_gs_crossfade_init(&r->fade, sample_rate);
	r->character = &CHARACTERS[0];
	r->preDelay = r->targetPreDelay = r->previousPreDelay = 1;
	r->time = 0;
	r->left = r->right = 0;
}

void ss_gs_reverb_free(SS_GSReverb *r) {
	for(int i = 0; i < SS_RVB_LINE_COUNT; i++) ss_gs_delay_free(&r->lines[i]);
}

void ss_gs_reverb_set_type(SS_GSReverb *r, int type) {
	r->character = &CHARACTERS[type >> 1];
	if(type & 1) ss_gs_fo_off(&r->inputLowPass);
	/* The character's pole is the hardware's damp pole directly: damp_pole is
	 * dampCorner's inverse, so no corner round trip. */
	else ss_gs_fo_damp_pole(&r->inputLowPass, r->character->inputPole);
}

void ss_gs_reverb_set_pre_delay(SS_GSReverb *r, double ms) {
	/* One 32 kHz sample more: the program reads the line before it writes it. */
	if(1 + ms * 32 == r->targetPreDelay) return;
	r->targetPreDelay = 1 + ms * 32;
	ss_gs_crossfade_request(&r->fade);
}

void ss_gs_reverb_set_time(SS_GSReverb *r, double gain) { r->time = gain; }

void ss_gs_reverb_set_damping(SS_GSReverb *r, double hz) {
	if(isinf(hz)) {
		ss_gs_fo_off(&r->dampLeft);
		ss_gs_fo_off(&r->dampRight);
	} else {
		ss_gs_fo_damp(&r->dampLeft, hz);
		ss_gs_fo_damp(&r->dampRight, hz);
	}
}

/* A read of what a stage wrote before this sample. */
static double rvb_before(const SS_GSReverb *r, int line, int delay) {
	return ss_gs_delay_read_sinc(&r->lines[line], delay * r->step - 1);
}

/* An output tap, read after this sample's writes.  EARLY is how many 32 kHz
 * samples earlier than the program it reads. */
static double rvb_tap(const SS_GSReverb *r, SS_GSReverbTap tap, int early) {
	/* The taps on the diffuser's lines come before its delay, which the pre
	 * delay line holds here. */
	const int shift = tap.line <= SS_RVB_DIFF3 ? r->character->diffuser[3] : 0;
	return ss_gs_delay_read_sinc(&r->lines[tap.line],
		(tap.delay - shift - early) * r->step - RVB_LOOKAHEAD);
}

void ss_gs_reverb_process(SS_GSReverb *r, double x) {
	const SS_GSReverbCharacter *c = r->character;
	const double step = r->step;
	const double d1 = rvb_before(r, SS_RVB_DIFF1, c->diffuser[0]);
	const double d2 = rvb_before(r, SS_RVB_DIFF2, c->diffuser[1]);
	const double d3 = rvb_before(r, SS_RVB_DIFF3, c->diffuser[2]);
	const double l1 = rvb_before(r, SS_RVB_L_AP1, c->left[0]);
	const double lMid = rvb_before(r, SS_RVB_L_SEG1, c->left[1]);
	const double l2 = rvb_before(r, SS_RVB_L_AP2, c->left[2]);
	const double lLoop = rvb_before(r, SS_RVB_L_SEG2, c->left[3]);
	const double r1 = rvb_before(r, SS_RVB_R_AP1, c->right[0]);
	const double rMid = rvb_before(r, SS_RVB_R_SEG1, c->right[1]);
	const double r2 = rvb_before(r, SS_RVB_R_AP2, c->right[2]);
	const double rLoop = rvb_before(r, SS_RVB_R_SEG2, c->right[3]);

	if(ss_gs_crossfade_tick(&r->fade)) {
		r->previousPreDelay = r->preDelay;
		r->preDelay = r->targetPreDelay;
	}
	const double input = ss_gs_fo_process(&r->inputLowPass,
		ss_gs_fo_process(&r->dcBlocker, (float)x));
	ss_gs_delay_write(&r->lines[SS_RVB_PRE], (float)(c->inputGain * RVB_PRE_GAIN * input));
	double pre = ss_gs_delay_read_sinc(&r->lines[SS_RVB_PRE],
		(r->preDelay + c->diffuser[3]) * step + RVB_LOOKAHEAD);
	if(r->fade.active) {
		const double old = ss_gs_delay_read_sinc(&r->lines[SS_RVB_PRE],
			(r->previousPreDelay + c->diffuser[3]) * step + RVB_LOOKAHEAD);
		pre = old + r->fade.gain * (pre - old);
	}
	/* The diffuser: w = x - g w[n-N], y = w[n-N] + g w. */
	const double w1 = pre - RVB_ALLPASS * d1;
	const double w2 = d1 + RVB_ALLPASS * w1 - RVB_ALLPASS * d2;
	const double w3 = d2 + RVB_ALLPASS * w2 - RVB_ALLPASS * d3;
	ss_gs_delay_write(&r->lines[SS_RVB_DIFF1], (float)w1);
	ss_gs_delay_write(&r->lines[SS_RVB_DIFF2], (float)w2);
	ss_gs_delay_write(&r->lines[SS_RVB_DIFF3], (float)w3);
	const double diffused = d3 + RVB_ALLPASS * w3;
	/* The tanks, each fed by the diffused signal. */
	const double lw1 = r->time * ss_gs_fo_process(&r->dampLeft, (float)lLoop)
		+ diffused - RVB_ALLPASS * l1;
	const double lw2 = lMid - RVB_ALLPASS * l2;
	ss_gs_delay_write(&r->lines[SS_RVB_L_AP1], (float)lw1);
	ss_gs_delay_write(&r->lines[SS_RVB_L_SEG1], (float)(l1 + RVB_ALLPASS * lw1));
	ss_gs_delay_write(&r->lines[SS_RVB_L_AP2], (float)lw2);
	ss_gs_delay_write(&r->lines[SS_RVB_L_SEG2], (float)(l2 + RVB_ALLPASS * lw2));
	const double rw1 = r->time * ss_gs_fo_process(&r->dampRight, (float)rLoop)
		+ diffused - RVB_ALLPASS * r1;
	const double rw2 = rMid - RVB_ALLPASS * r2;
	ss_gs_delay_write(&r->lines[SS_RVB_R_AP1], (float)rw1);
	ss_gs_delay_write(&r->lines[SS_RVB_R_SEG1], (float)(r1 + RVB_ALLPASS * rw1));
	ss_gs_delay_write(&r->lines[SS_RVB_R_AP2], (float)rw2);
	ss_gs_delay_write(&r->lines[SS_RVB_R_SEG2], (float)(r2 + RVB_ALLPASS * rw2));

	double left = 0, right = 0;
	for(int i = 0; i < 4; i++) {
		left += rvb_tap(r, c->outLeft[i], 1);
		right += rvb_tap(r, c->outRight[i], 0);
	}
	r->left = left;
	r->right = right;
}

void ss_gs_reverb_clear(SS_GSReverb *r) {
	for(int i = 0; i < SS_RVB_LINE_COUNT; i++) ss_gs_delay_clear(&r->lines[i]);
	ss_gs_fo_clear(&r->dcBlocker);
	ss_gs_fo_clear(&r->inputLowPass);
	ss_gs_fo_clear(&r->dampLeft);
	ss_gs_fo_clear(&r->dampRight);
	ss_gs_crossfade_clear(&r->fade);
	r->left = r->right = 0;
}
