/*
 * pitch_shifter.h
 * The pitch shifters: one line, one or more voices. Each voice is a ramp
 * through a window: two reads half a window apart move at 1 - ratio samples
 * per sample (down for a higher pitch) and jump back by a window at its end.
 * Each read's gain is a triangle of its window position, so the two reads
 * crossfade linearly. Every voice has a second pair of reads one 32 kHz
 * sample earlier, for an output that runs ahead of the line (the shared
 * stage's left output of the mono types). Voice 0 can feed back through a DC
 * blocker. Port of upstream
 * effects/gs/implementation/dsp/blocks/pitch_shifter.ts.
 */
#ifndef SS_GS_BLOCKS_PITCH_SHIFTER_H
#define SS_GS_BLOCKS_PITCH_SHIFTER_H

#include "crossfade.h"
#include "delay_line.h"
#include "first_order_filter.h"

typedef struct {
	/* Each voice's output this sample, at the line's timing. */
	double output[2], early[2];
	SS_GSDelay line;
	SS_GSFirstOrder dcBlocker;
	/* One 32 kHz sample in host samples. */
	double step;
	/* Per voice: the window position (0-1) of its first read, its step per
	 * host sample, the window and the pre delay in 32 kHz samples. */
	double phases[2], increments[2], windows[2];
	/* The pre delays in 32 kHz samples: the ones read, the ones set, and the
	 * ones read before them while a change crossfades. */
	double preDelays[2], targetPreDelays[2], previousPreDelays[2];
	SS_GSCrossfade fade;
	double feedback;
	unsigned voices;
} SS_GSPitchShifter;

void ss_gs_pitch_shifter_init(SS_GSPitchShifter *p, double sample_rate,
                              unsigned voices);
void ss_gs_pitch_shifter_free(SS_GSPitchShifter *p);
/* ratio is the pitch ratio (2 is an octave up), window the window in ms. */
void ss_gs_pitch_shifter_set_voice(SS_GSPitchShifter *p, unsigned voice,
                                   double ratio, double window);
/* The pre delay in ms (the PreDly column). */
void ss_gs_pitch_shifter_set_pre_delay(SS_GSPitchShifter *p, unsigned voice,
                                       double ms);
/* The feedback gain of voice 0 (its output one 32 kHz sample ago back into
 * the input). */
void ss_gs_pitch_shifter_set_feedback(SS_GSPitchShifter *p, double gain);
/* One mono sample; the results land in output/early. */
void ss_gs_pitch_shifter_process(SS_GSPitchShifter *p, double x);
void ss_gs_pitch_shifter_clear(SS_GSPitchShifter *p);

#endif /* SS_GS_BLOCKS_PITCH_SHIFTER_H */
