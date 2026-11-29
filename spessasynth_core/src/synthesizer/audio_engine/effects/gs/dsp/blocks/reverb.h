/*
 * reverb.h
 * The Reverb block: a mono input through a DC blocker and an input low pass
 * into a pre delay, a diffuser of three Schroeder allpasses and a delay, then
 * two independent tanks (allpass, delay, allpass, delay, a damping low pass
 * and the time gain back to the start).  The stereo image comes from the
 * output taps alone, four per side spread over both tanks.  The delays are the
 * hardware's 32 kHz sample counts, read band-limited at other rates; the left
 * output is one 32 kHz sample earlier than the program's.
 * Port of upstream effects/gs/implementation/dsp/blocks/reverb.ts.
 */
#ifndef SS_GS_BLOCKS_REVERB_H
#define SS_GS_BLOCKS_REVERB_H

#include <stdbool.h>

#include "crossfade.h"
#include "delay_line.h"
#include "first_order_filter.h"

/* One line per stage: the pre delay, the diffuser's three allpasses, then per
 * tank the first allpass, its output, the second allpass and its output (the
 * segment that feeds back).  The diffuser's plain delay rides on the pre
 * delay line (a delay in front of the allpasses is the same as one behind). */
enum {
	SS_RVB_PRE = 0, SS_RVB_DIFF1, SS_RVB_DIFF2, SS_RVB_DIFF3,
	SS_RVB_L_AP1, SS_RVB_L_SEG1, SS_RVB_L_AP2, SS_RVB_L_SEG2,
	SS_RVB_R_AP1, SS_RVB_R_SEG1, SS_RVB_R_AP2, SS_RVB_R_SEG2,
	SS_RVB_LINE_COUNT
};

/* One character (Room, Stage, Hall), the "1" and "2" types differing only in
 * the input low pass.  Delays are 32 kHz samples. */
typedef struct { int line, delay; } SS_GSReverbTap;
typedef struct {
	double inputGain, inputPole;
	int diffuser[4];            /* three allpasses, then the plain delay */
	int left[4], right[4];      /* allpass, delay, allpass, delay */
	SS_GSReverbTap outLeft[4], outRight[4];
} SS_GSReverbCharacter;

typedef struct {
	/* The output of the last process(). */
	double left, right;
	SS_GSDelay lines[SS_RVB_LINE_COUNT];
	SS_GSFirstOrder dcBlocker, inputLowPass, dampLeft, dampRight;
	/* One 32 kHz sample in host samples. */
	double step;
	const SS_GSReverbCharacter *character;
	/* The pre delay read, the one set, and the one read before it while a
	 * change crossfades (32 kHz samples). */
	double preDelay, targetPreDelay, previousPreDelay;
	SS_GSCrossfade fade;
	/* The gain per pass through a tank. */
	double time;
} SS_GSReverb;

void ss_gs_reverb_init(SS_GSReverb *r, double sample_rate);
void ss_gs_reverb_free(SS_GSReverb *r);
/* Type 0-5: Room 1, Room 2, Stage 1, Stage 2, Hall 1, Hall 2. */
void ss_gs_reverb_set_type(SS_GSReverb *r, int type);
/* The pre delay in ms (the PreDly column). */
void ss_gs_reverb_set_pre_delay(SS_GSReverb *r, double ms);
/* The gain per pass through a tank (reverbTime). */
void ss_gs_reverb_set_time(SS_GSReverb *r, double gain);
/* The tanks' damping corner in Hz (the HF column), infinite for none. */
void ss_gs_reverb_set_damping(SS_GSReverb *r, double hz);
/* One mono sample; the result lands in left/right. */
void ss_gs_reverb_process(SS_GSReverb *r, double x);
void ss_gs_reverb_clear(SS_GSReverb *r);

#endif /* SS_GS_BLOCKS_REVERB_H */
