/*
 * modulated_delay.h
 * The delay line of every chorus and flanger: the input plus the feedback
 * through a DC blocker and a tone filter into one line, read at several places
 * that an LFO moves.  Port of upstream
 * effects/gs/implementation/dsp/blocks/modulated_delay.ts.
 */
#ifndef SS_GS_BLOCKS_MODULATED_DELAY_H
#define SS_GS_BLOCKS_MODULATED_DELAY_H

#include <stdbool.h>

#include "crossfade.h"
#include "delay_line.h"
#include "first_order_filter.h"

/* The step flanger's smoother after the held LFO: a one-pole of 3.2 ms (its
 * pole per 32 kHz sample). */
#define SS_GS_STEP_POLE (8112.0 / 8192.0)

typedef struct {
	/* The reads of this sample. */
	double *output;
	/* The tone filter in the loop (and the gain into the line), off by default. */
	SS_GSFirstOrder tone;
	SS_GSDelay line;
	SS_GSFirstOrder dc_blocker;
	SS_GSCrossfade fade;
	/* Each read's pre delay and swing in 32 kHz samples: the ones read, the
	 * ones set, and the ones read before them while a change crossfades. */
	double *pre_delays, *swings, *target_pre_delays, *target_swings;
	double *previous_pre_delays, *previous_swings;
	/* This sample's delay of each read in 32 kHz samples, and with the
	 * previous settings. */
	double *offsets, *delays, *previous_delays;
	/* The smoothed triangle of each read. */
	double *smoothed;
	int reads;
	/* One 32 kHz sample in host samples. */
	double step, step_smoothing;
	double smoothing, feedback;
	bool flanger;
} SS_GSModulatedDelay;

/** max_delay_ms is the longest delay of any read (pre delay plus swing). */
bool ss_gs_mod_delay_init(SS_GSModulatedDelay *m, double sample_rate,
                          double max_delay_ms, int reads);
void ss_gs_mod_delay_free(SS_GSModulatedDelay *m);
void ss_gs_mod_delay_set_curve(SS_GSModulatedDelay *m, bool flanger);
/** The DC blocker on the input, on by default (a cascaded line fed by another
 *  line's read has none). */
void ss_gs_mod_delay_set_dc_blocker(SS_GSModulatedDelay *m, bool on);
/** Smooth the triangle of each read (the step flanger, whose LFO phase is
 *  held in steps). */
void ss_gs_mod_delay_set_step_smoothing(SS_GSModulatedDelay *m, bool smooth);
void ss_gs_mod_delay_set_pre_delay(SS_GSModulatedDelay *m, int read, double ms);
void ss_gs_mod_delay_set_depth(SS_GSModulatedDelay *m, int read, double ms);
void ss_gs_mod_delay_set_phase(SS_GSModulatedDelay *m, int read, double degrees);
void ss_gs_mod_delay_set_feedback(SS_GSModulatedDelay *m, double gain);
void ss_gs_mod_delay_process(SS_GSModulatedDelay *m, double x, double phase);
void ss_gs_mod_delay_clear(SS_GSModulatedDelay *m);

#endif /* SS_GS_BLOCKS_MODULATED_DELAY_H */
