/*
 * xg_blocks.h
 * The XG effect blocks: the type runner plus the system-effect mixing (return,
 * equal-power pan, sends) and the variation/insertion part routing. Port of upstream
 * effects/xg/implementation/{system_effect,reverb,chorus,variation,insertion}.ts.
 */
#ifndef SS_XG_DSP_XG_BLOCKS_H
#define SS_XG_DSP_XG_BLOCKS_H

#include <stdbool.h>
#include "effect_block.h"

typedef struct {
	SS_XGBlockRunner runner;
	SS_XGBlock kind;
	int return_level, pan;
	int send_to_reverb, send_to_chorus;
	int part;
	bool insertion;   /* variation: insertion connection vs system */
} SS_XGUnit;

SS_XGUnit *ss_xg_reverb_unit_new(double sampleRate, int maxBufferSize);
SS_XGUnit *ss_xg_chorus_unit_new(double sampleRate, int maxBufferSize);
SS_XGUnit *ss_xg_variation_unit_new(double sampleRate, int maxBufferSize);
SS_XGUnit *ss_xg_insertion_unit_new(double sampleRate, int maxBufferSize);
void ss_xg_unit_free(SS_XGUnit *u);

void ss_xg_unit_set_type(SS_XGUnit *u, uint32_t type);
uint32_t ss_xg_unit_get_type(const SS_XGUnit *u);
void ss_xg_unit_set_parameter(SS_XGUnit *u, int param, int value);
void ss_xg_unit_reset(SS_XGUnit *u);
void ss_xg_unit_clear(SS_XGUnit *u);

/* Variation/insertion part routing: a part change clears the block (its old echo
 * would play on with the next part). The variation's insertion mode change clears too. */
void ss_xg_unit_set_part(SS_XGUnit *u, int part);
void ss_xg_unit_set_insertion(SS_XGUnit *u, bool insertion);

/* System connection: run wet, mix return/pan into the destination, send to the other
 * blocks. chorusLeft/Right and reverbLeft/Right may be NULL where a block has no send. */
void ss_xg_unit_process_system(SS_XGUnit *u, const float *iL, const float *iR,
                               float *oL, float *oR, int startIndex, int n,
                               float *chorusL, float *chorusR, float *reverbL, float *reverbR);
/* Insertion connection: the effect output replaces the part's signal. */
void ss_xg_unit_process_insertion(SS_XGUnit *u, float *iL, float *iR, int n);

#endif /* SS_XG_DSP_XG_BLOCKS_H */
