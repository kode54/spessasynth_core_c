/*
 * gate_reverb.h
 * The Gate Reverb block: a mono input through a DC blocker and a diffuser of
 * four Schroeder allpasses into a line that twelve taps per side read, spread
 * over the gate time.  There is no feedback, so the sound stops at the gate
 * time.  Everything is linear, so the pre delay is part of the taps; the left
 * taps read one 32 kHz sample earlier than the program's, except where that
 * would need a future sample.  Port of upstream
 * effects/gs/implementation/dsp/blocks/gate_reverb.ts.
 */
#ifndef SS_GS_BLOCKS_GATE_REVERB_H
#define SS_GS_BLOCKS_GATE_REVERB_H

#include <stdbool.h>

#include "crossfade.h"
#include "delay_line.h"
#include "first_order_filter.h"

typedef struct {
	/* The output of the last process(). */
	double left, right;
	SS_GSFirstOrder dcBlocker;
	SS_GSDelay diffuser[4], line;
	/* One 32 kHz sample in host samples. */
	double step;
	/* The tap delays in host samples: the ones read, the ones set, and the
	 * ones read before them while a change crossfades. */
	double delaysLeft[12], delaysRight[12];
	double targetsLeft[12], targetsRight[12];
	double previousLeft[12], previousRight[12];
	SS_GSCrossfade fade;
	/* The current tap gains over 128, 24 per pattern (left then right). */
	const int *gains;
	/* The pre delay and gate time in 32 kHz samples. */
	double preDelay, gateTime;
} SS_GSGateReverb;

void ss_gs_gate_reverb_init(SS_GSGateReverb *g, double sample_rate);
void ss_gs_gate_reverb_free(SS_GSGateReverb *g);
/* Type 0-3: Normal, Reverse, Sweep 1, Sweep 2. */
void ss_gs_gate_reverb_set_pattern(SS_GSGateReverb *g, int pattern);
/* The pre delay in ms (the PreDly column). */
void ss_gs_gate_reverb_set_pre_delay(SS_GSGateReverb *g, double ms);
/* The gate time in ms, 5 to 500. */
void ss_gs_gate_reverb_set_gate_time(SS_GSGateReverb *g, double ms);
/* One mono sample; the result lands in left/right. */
void ss_gs_gate_reverb_process(SS_GSGateReverb *g, double x);
void ss_gs_gate_reverb_clear(SS_GSGateReverb *g);

#endif /* SS_GS_BLOCKS_GATE_REVERB_H */
