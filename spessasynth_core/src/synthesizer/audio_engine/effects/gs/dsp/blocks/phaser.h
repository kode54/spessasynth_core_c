/*
 * phaser.h
 * The phaser: per channel input + resonance feedback, a DC blocker and eight
 * equal first-order all-pass sections; one LFO moves every pole. Call step
 * once per sample, then process(channel, x). Port of upstream
 * effects/gs/implementation/dsp/blocks/phaser.ts.
 */
#ifndef SS_GS_BLOCKS_PHASER_H
#define SS_GS_BLOCKS_PHASER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lfo.h"
#include "first_order_filter.h"

#define SS_EFX_PHASER_SECTIONS 8
#define SS_EFX_PHASER_CHANNELS 2
typedef struct {
	SS_GSLfo lfo;
	double scale, feedback_fraction, coefficient;
	double manual, sweep, depth, resonance;
	int feedback_delay, history_length;
	SS_GSFirstOrder dc[SS_EFX_PHASER_CHANNELS];
	double states[SS_EFX_PHASER_CHANNELS * SS_EFX_PHASER_SECTIONS];
	double *history;
} SS_EFXPhaser;

void ss_efx_phaser_init(SS_EFXPhaser *p, double sr);
void ss_efx_phaser_free(SS_EFXPhaser *p);
void ss_efx_phaser_set_manual(SS_EFXPhaser *p, int value);
void ss_efx_phaser_set_rate(SS_EFXPhaser *p, double hz);
void ss_efx_phaser_set_depth(SS_EFXPhaser *p, double depth);
void ss_efx_phaser_set_resonance(SS_EFXPhaser *p, int value);
void ss_efx_phaser_step(SS_EFXPhaser *p);
double ss_efx_phaser_process(SS_EFXPhaser *p, int channel, double x);
void ss_efx_phaser_clear(SS_EFXPhaser *p);

#endif /* SS_GS_BLOCKS_PHASER_H */
