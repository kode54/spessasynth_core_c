/*
 * delay.h
 * The line of the delays: the input (with the feedback the effect adds to it)
 * through a DC blocker into one line, read at several taps.  One tap feeds back
 * through the HF damp.  The feedback is that tap read one 32 kHz sample
 * further back through its own copy of the damp, which is the same signal at
 * every rate.  A tap between the whole 32 kHz samples the columns give mixes
 * its two neighbors linearly; a tap change crossfades unless set_crossfade
 * turned it off.  Port of upstream
 * effects/gs/implementation/dsp/blocks/delay.ts.
 */
#ifndef SS_GS_BLOCKS_TAP_DELAY_H
#define SS_GS_BLOCKS_TAP_DELAY_H

#include <stdbool.h>

#include "crossfade.h"
#include "delay_line.h"
#include "first_order_filter.h"

typedef struct {
	/* The reads of this sample, through the damp when damped is on. */
	double *output;
	SS_GSDelay line;
	SS_GSFirstOrder dc_blocker;
	/* One damp per tap, plus the feedback's own copy. */
	SS_GSFirstOrder *damp_taps;
	SS_GSFirstOrder damp_feedback;
	SS_GSCrossfade fade;
	/* The taps in 32 kHz samples: the ones read, the ones set, and the ones
	 * read before them while a change crossfades. */
	double *taps, *targets, *previous;
	/* One 32 kHz sample in host samples. */
	double step;
	int tap_count, feedback_tap;
	bool fading, damped;
} SS_GSTapDelay;

/** tap_count reads, max_delay_ms the longest tap. */
bool ss_gs_tap_delay_init(SS_GSTapDelay *d, double sample_rate, int tap_count,
                          double max_delay_ms);
void ss_gs_tap_delay_free(SS_GSTapDelay *d);
/** @p ms is in ms; the hardware's taps are whole 32 kHz samples. */
void ss_gs_tap_delay_set_tap(SS_GSTapDelay *d, int tap, double ms);
/** Crossfade tap changes (on by default).  Off for a tap that slews by itself. */
void ss_gs_tap_delay_set_crossfade(SS_GSTapDelay *d, bool on);
/** The tap that feeds back through the damp (tap 0 if never set). */
void ss_gs_tap_delay_set_feedback_tap(SS_GSTapDelay *d, int tap);
/** Damp every output tap, not only the feedback. */
void ss_gs_tap_delay_set_damp_taps(SS_GSTapDelay *d, bool on);
/** The HF damp corner in Hz, infinite for Bypass. */
void ss_gs_tap_delay_set_hf_damp(SS_GSTapDelay *d, double frequency);
/** The damped feedback tap @p samples 32 kHz samples ago: once per sample,
 *  before ss_gs_tap_delay_process. */
double ss_gs_tap_delay_feedback(SS_GSTapDelay *d, int samples);
void ss_gs_tap_delay_process(SS_GSTapDelay *d, double x);
void ss_gs_tap_delay_clear(SS_GSTapDelay *d);

#endif /* SS_GS_BLOCKS_TAP_DELAY_H */
