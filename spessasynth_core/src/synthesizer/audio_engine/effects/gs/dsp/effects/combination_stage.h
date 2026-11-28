/*
 * combination_stage.h
 * One effect of the series and parallel combinations, with an output for the
 * left and the right side: the chorus, the flanger or the delay.  Its
 * parameters start at 1 or 6 (base), and the type may hand it one of them
 * moved by an EFX control source.  Port of upstream
 * effects/gs/implementation/dsp/effects/combination_stage.ts.
 */
#ifndef SS_GS_EFFECTS_COMBINATION_STAGE_H
#define SS_GS_EFFECTS_COMBINATION_STAGE_H

#include <stdbool.h>
#include <stdint.h>

/* A line fed by a mono mix of both sides: a quarter of each side (the mono
 * mix halves them) and the 127/128 into the line. */
#define SS_COMB_STAGE_MIX_GAIN ((0.5 * 127.0) / 128.0)

/* The second stage of a combination. */
enum {
	SS_COMB_STAGE_CHORUS = 0,
	SS_COMB_STAGE_FLANGER = 1,
	SS_COMB_STAGE_DELAY = 2
};

typedef struct SS_CombStage SS_CombStage;

struct SS_CombStage {
	/* The outputs of this sample (the same for the mono effects). */
	double left, right;
	/* One of the kinds above, so the type can release the right blocks. */
	int kind;
	/* The stage's parameters start at base.  The modulation stage takes the
	 * feedback parameter value, which the delay stage does not have. */
	void (*update)(SS_CombStage *self, const uint8_t *parameters, int base,
	               int feedback);
	/** @param x The input, without the feedback. */
	void (*process)(SS_CombStage *self, double x);
	void (*clear)(SS_CombStage *self);
};

/**
 * Builds a chorus, flanger or delay stage.
 *
 * The shared stage reads the left input one 32 kHz sample late and writes the
 * right output one sample late, so the two sides read the line a sample
 * apart: -1 for the left read one sample earlier (a line fed from both
 * inputs), 1 for the right read one sample later (the parallel combinations'
 * effect 2, whose chorus/flanger mixes two reads per side), 0 for neither
 * (the drive combinations, whose dry signal is as late as the line's input).
 */
SS_CombStage *ss_comb_stage_create(int kind, double sample_rate, int skew);
/**
 * A modulation stage (a chorus or a flanger) with its skew and whether each
 * side mixes the two reads of a pair, so the caller can build the unskewed
 * stage that mixes a single pair for both sides (the parallel chorus and
 * flanger).
 */
SS_CombStage *ss_comb_mod_stage_create(int kind, double sample_rate, int skew,
                                       bool paired);
void ss_comb_stage_free(SS_CombStage *stage);

#endif /* SS_GS_EFFECTS_COMBINATION_STAGE_H */
