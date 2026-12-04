/*
 * delay_memory.h
 * The delay memory of an effect block, shared by every type the block can run.
 * Only one type runs at a time, so each type takes its lines from the start of the
 * same buffer; the buffer grows while the types are built (never while they run).
 * Port of upstream effects/dsp/delay_memory.ts.
 */
#ifndef SS_DSP_DELAY_MEMORY_H
#define SS_DSP_DELAY_MEMORY_H

#include <stddef.h>
#include "delay_line.h"

typedef struct {
	float *buffer;
	size_t length, cursor;
	SS_DSPDelay **lines;   /* individually allocated so pointers stay stable */
	unsigned *offsets;
	size_t line_count, line_cap;
} SS_DSPDelayMemory;

void ss_dsp_delay_memory_init(SS_DSPDelayMemory *m);
void ss_dsp_delay_memory_free(SS_DSPDelayMemory *m);
/* Start the lines of the next type at the beginning of the buffer. */
void ss_dsp_delay_memory_rewind(SS_DSPDelayMemory *m);
/* A delay line living in this memory. */
SS_DSPDelay *ss_dsp_delay_memory_line(SS_DSPDelayMemory *m, unsigned maxDelay);

#endif /* SS_DSP_DELAY_MEMORY_H */
