/*
 * tremolo.h
 * Tremolo / auto pan: an LFO moving the gain of both channels, in phase
 * (tremolo) or against each other (auto pan). Call process once per sample,
 * then read left/right. Port of upstream
 * effects/gs/implementation/dsp/blocks/tremolo.ts.
 */
#ifndef SS_GS_BLOCKS_TREMOLO_H
#define SS_GS_BLOCKS_TREMOLO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lfo.h"

typedef struct {
	double left, right;
	SS_GSLfo lfo;
	double smoothing;
	bool pan;
	int wave;
	double depth, rest, smoothed;
} SS_EFXTremolo;

void ss_efx_tremolo_init(SS_EFXTremolo *t, double sr);
void ss_efx_tremolo_set_pan(SS_EFXTremolo *t, bool pan);
void ss_efx_tremolo_set_wave(SS_EFXTremolo *t, int wave);
void ss_efx_tremolo_set_rate(SS_EFXTremolo *t, double hz);
void ss_efx_tremolo_set_depth(SS_EFXTremolo *t, double depth);
void ss_efx_tremolo_process(SS_EFXTremolo *t);
void ss_efx_tremolo_clear(SS_EFXTremolo *t);

#endif /* SS_GS_BLOCKS_TREMOLO_H */
