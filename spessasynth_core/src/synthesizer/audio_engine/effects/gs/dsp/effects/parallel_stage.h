/*
 * parallel_stage.h
 * One effect of the parallel combinations with a drive, phaser, auto wah or
 * rotary: 0x1103-0x1108 run one of these on each input.  Its parameters start
 * at 1 or 6 (base), and the type's EFX control source moves one of them
 * (target).  Port of upstream
 * effects/gs/implementation/dsp/effects/parallel_stage.ts.
 */
#ifndef SS_GS_EFFECTS_PARALLEL_STAGE_H
#define SS_GS_EFFECTS_PARALLEL_STAGE_H

#include <stdbool.h>
#include <stdint.h>

/* The effect. */
enum {
	SS_PARALLEL_DRIVE = 0,
	SS_PARALLEL_PHASER = 1,
	SS_PARALLEL_WAH = 2,
	SS_PARALLEL_ROTARY = 3
};

typedef struct SS_ParallelStage SS_ParallelStage;

struct SS_ParallelStage {
	/* The outputs of this sample (a mono stage puts one value in both). */
	double left, right;
	/* One of the kinds above, so the type can release the right blocks. */
	int kind;
	/* The parameter the EFX control source moves, from the stage's first. */
	int target;
	/* The right output is one 32 kHz sample late already (the rotary's
	 * reads), else the type delays it. */
	bool lagged;
	/**
	 * @param parameters The effect's parameters.
	 * @param base The index of this stage's first parameter (0 or 5).
	 * @param control The target parameter with the control source's offset
	 * added.
	 */
	void (*update)(SS_ParallelStage *self, const uint8_t *parameters, int base,
	               int control);
	void (*process)(SS_ParallelStage *self, double x);
	void (*clear)(SS_ParallelStage *self);
	/* After a type select: only the rotary has rotors to straighten out. */
	void (*settle)(SS_ParallelStage *self);
};

SS_ParallelStage *ss_parallel_stage_create(int kind, double sample_rate);
void ss_parallel_stage_free(SS_ParallelStage *stage);

#endif /* SS_GS_EFFECTS_PARALLEL_STAGE_H */
