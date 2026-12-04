/*
 * xg_effect.h
 * The Yamaha XG effect blocks (MU2000 rewrite). A block owns the type runner
 * (every type of the block over one shared delay memory) and the system-effect
 * mixing: return gain, equal-power pan and sends. The variation and insertion
 * blocks route a part and run in the insertion or system connection.
 *
 * Public interface of the replaceable XG effects. The type runner and the DSP
 * blocks are internal; this header exposes the block handle and its mixing fields.
 */
#ifndef SS_XG_EFFECT_H
#define SS_XG_EFFECT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The internal type runner (effects/xg/dsp/effect_block.h). */
struct SS_XGBlockRunner;

/* A block: reverb, chorus, variation or one insertion unit. The mixing fields are
 * public so the SysEx handlers can set them; the runner is internal. */
typedef struct SS_XGEffectBlock {
	struct SS_XGBlockRunner *runner;
	int kind;                  /* SS_XGBlock: 0 reverb, 1 chorus, 2 variation, 3 insertion */
	int return_level;          /* system return, 64 = unity */
	int pan;                   /* system pan, 1-127, 64 = center */
	int send_to_reverb;        /* wet send to the reverb block, 64 = -3 dB */
	int send_to_chorus;        /* wet send to the chorus block */
	int part_number;           /* variation/insertion: the part the block runs on */
	bool insertion;            /* variation: insertion connection (true) vs system */
} SS_XGEffectBlock;

/* The four blocks. Defaults: reverb HALL 1, chorus CHORUS 1, variation DELAY L,C,R
 * (insertion), insertion DISTORTION. */
SS_XGEffectBlock *ss_xg_reverb_block_new(double sample_rate, int max_buffer_size);
SS_XGEffectBlock *ss_xg_chorus_block_new(double sample_rate, int max_buffer_size);
SS_XGEffectBlock *ss_xg_variation_block_new(double sample_rate, int max_buffer_size);
SS_XGEffectBlock *ss_xg_insertion_block_new(double sample_rate, int max_buffer_size);
void ss_xg_block_destroy(SS_XGEffectBlock *b);

void ss_xg_block_set_type(SS_XGEffectBlock *b, uint32_t type);
uint32_t ss_xg_block_get_type(const SS_XGEffectBlock *b);
void ss_xg_block_set_parameter(SS_XGEffectBlock *b, int param, int value);
void ss_xg_block_reset(SS_XGEffectBlock *b);
void ss_xg_block_clear(SS_XGEffectBlock *b);

/* Part routing: a part change clears the block (its old echo would play on with the
 * next part). The variation's connection change clears too. */
void ss_xg_block_set_part(SS_XGEffectBlock *b, int part);
void ss_xg_block_set_insertion(SS_XGEffectBlock *b, bool insertion);

/* System connection: run wet, mix return/pan into the destination at startIndex, and
 * send to the other blocks. chorus/reverb buffers may be NULL where there is no send. */
void ss_xg_block_process_system(SS_XGEffectBlock *b, const float *iL, const float *iR,
                                float *oL, float *oR, int startIndex, int n,
                                float *chorusL, float *chorusR, float *reverbL, float *reverbR);
/* Insertion connection: the effect output replaces the part's signal in place. */
void ss_xg_block_process_insertion(SS_XGEffectBlock *b, float *iL, float *iR, int n);

#ifdef __cplusplus
}
#endif

#endif /* SS_XG_EFFECT_H */
