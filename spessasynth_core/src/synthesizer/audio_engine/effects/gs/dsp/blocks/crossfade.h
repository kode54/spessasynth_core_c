/*
 * crossfade.h
 * The crossfade of a block whose delays jump when a parameter changes: the old
 * reads fade out while the new ones fade in. After clear(), the first change
 * applies at once. Port of upstream
 * effects/gs/implementation/dsp/blocks/crossfade.ts.
 */
#ifndef SS_GS_BLOCKS_CROSSFADE_H
#define SS_GS_BLOCKS_CROSSFADE_H

#include <stdbool.h>

typedef struct {
	/* The weight of the current reads, 1 when no fade runs. */
	double gain, step;
	bool active, pending, immediate;
} SS_GSCrossfade;

void ss_gs_crossfade_init(SS_GSCrossfade *c, double sample_rate);
/** Marks the target settings as changed. */
void ss_gs_crossfade_request(SS_GSCrossfade *c);
/** Steps the fade, once per sample before the reads. True when the block now
 *  takes its target: the current settings become the previous ones. */
bool ss_gs_crossfade_tick(SS_GSCrossfade *c);
void ss_gs_crossfade_clear(SS_GSCrossfade *c);

#endif /* SS_GS_BLOCKS_CROSSFADE_H */
