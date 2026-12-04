/*
 * xg_blocks.c
 * The XG effect blocks: the type runner plus the MU2000 system-effect mixing and
 * the variation/insertion part routing. Port of upstream
 * effects/xg/implementation/{system_effect,reverb,chorus,variation,insertion}.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>

#include "xg_blocks.h"
#include "effect_list.h"

/* The return at 64: parts reach the blocks 3.5 dB over dry, making up the pan law's 3 dB at center. */
#define RETURN_GAIN 1.5
/* A send at 64 is -3 dB (the center of the return's pan law). */
#define SEND_GAIN 0.7071067811865476

static void mix_system_effect(SS_XGEffectBlock *b, float *oL, float *oR, int startIndex, int n) {
	const double gain = (RETURN_GAIN * b->return_level) / 64.0;
	int pan = b->pan < 1 ? 1 : (b->pan > 127 ? 127 : b->pan);
	const double realPan = (pan - 1) / 126.0;
	const double gainLeft = cos((M_PI / 2) * realPan) * gain;
	const double gainRight = sin((M_PI / 2) * realPan) * gain;
	for(int i = 0; i < n; i++) {
		oL[startIndex + i] += (float)(b->runner->output_left[i] * gainLeft);
		oR[startIndex + i] += (float)(b->runner->output_right[i] * gainRight);
	}
}
static void send_to_block(SS_XGEffectBlock *b, float *iL, float *iR, int level, int n) {
	if(level == 0 || !iL || !iR) return;
	const double gain = (SEND_GAIN * level) / 64.0;
	for(int i = 0; i < n; i++) {
		iL[i] += (float)(b->runner->output_left[i] * gain);
		iR[i] += (float)(b->runner->output_right[i] * gain);
	}
}

static SS_XGEffectBlock *block_new(double sr, int maxBuf, int kind,
                                   const SS_XGEffectEntry *entries, size_t count,
                                   uint32_t default_type, uint32_t fallback_type) {
	SS_XGEffectBlock *b = (SS_XGEffectBlock *)calloc(1, sizeof(*b));
	if(!b) return NULL;
	b->runner = (SS_XGBlockRunner *)calloc(1, sizeof(SS_XGBlockRunner));
	if(!b->runner) { free(b); return NULL; }
	ss_xg_block_runner_init(b->runner, (SS_XGBlock)kind, entries, count, default_type, fallback_type, sr, maxBuf);
	b->kind = kind;
	b->return_level = 64; b->pan = 64;
	b->send_to_reverb = 0; b->send_to_chorus = 0;
	b->part_number = 127;
	b->insertion = true;
	return b;
}
SS_XGEffectBlock *ss_xg_reverb_block_new(double sr, int maxBuf) {
	return block_new(sr, maxBuf, SS_XG_BLOCK_REVERB, SS_XG_REVERB_TYPES, SS_XG_REVERB_TYPE_COUNT, 0x0100, 0x0000);
}
SS_XGEffectBlock *ss_xg_chorus_block_new(double sr, int maxBuf) {
	return block_new(sr, maxBuf, SS_XG_BLOCK_CHORUS, SS_XG_CHORUS_TYPES, SS_XG_CHORUS_TYPE_COUNT, 0x4100, 0x0000);
}
SS_XGEffectBlock *ss_xg_variation_block_new(double sr, int maxBuf) {
	return block_new(sr, maxBuf, SS_XG_BLOCK_VARIATION, SS_XG_VARIATION_TYPES, SS_XG_VARIATION_TYPE_COUNT, 0x0500, 0x4000);
}
SS_XGEffectBlock *ss_xg_insertion_block_new(double sr, int maxBuf) {
	return block_new(sr, maxBuf, SS_XG_BLOCK_INSERTION, SS_XG_INSERTION_TYPES, SS_XG_INSERTION_TYPE_COUNT, 0x4900, 0x0000);
}
void ss_xg_block_destroy(SS_XGEffectBlock *b) {
	if(!b) return;
	ss_xg_block_runner_free(b->runner);
	free(b->runner);
	free(b);
}

void ss_xg_block_set_type(SS_XGEffectBlock *b, uint32_t type) { ss_xg_block_runner_set_type(b->runner, type); }
uint32_t ss_xg_block_get_type(const SS_XGEffectBlock *b) { return ss_xg_block_runner_get_type(b->runner); }
void ss_xg_block_set_parameter(SS_XGEffectBlock *b, int param, int value) {
	/* The chorus block takes parameters 1-9 and drops writes to 10-16. */
	if(b->kind == SS_XG_BLOCK_CHORUS && param >= 9) return;
	ss_xg_block_runner_set_parameter(b->runner, param, value);
}
void ss_xg_block_clear(SS_XGEffectBlock *b) { ss_xg_block_runner_clear(b->runner); }
void ss_xg_block_reset(SS_XGEffectBlock *b) {
	ss_xg_block_runner_reset(b->runner);
	b->return_level = 64; b->pan = 64;
	b->send_to_reverb = 0; b->send_to_chorus = 0;
	if(b->kind == SS_XG_BLOCK_VARIATION) { b->insertion = true; b->part_number = 127; }
	if(b->kind == SS_XG_BLOCK_INSERTION) b->part_number = 127;
}
void ss_xg_block_set_part(SS_XGEffectBlock *b, int part) {
	if(part != b->part_number && (b->kind == SS_XG_BLOCK_INSERTION ||
	   (b->kind == SS_XG_BLOCK_VARIATION && b->insertion)))
		ss_xg_block_clear(b);
	b->part_number = part;
}
void ss_xg_block_set_insertion(SS_XGEffectBlock *b, bool insertion) {
	if(insertion != b->insertion) ss_xg_block_clear(b);
	b->insertion = insertion;
}

void ss_xg_block_process_system(SS_XGEffectBlock *b, const float *iL, const float *iR,
                                float *oL, float *oR, int startIndex, int n,
                                float *chorusL, float *chorusR, float *reverbL, float *reverbR) {
	ss_xg_block_runner_run(b->runner, iL, iR, n, false);
	mix_system_effect(b, oL, oR, startIndex, n);
	if(b->kind == SS_XG_BLOCK_CHORUS) {
		send_to_block(b, reverbL, reverbR, b->send_to_reverb, n);
	} else if(b->kind == SS_XG_BLOCK_VARIATION) {
		send_to_block(b, chorusL, chorusR, b->send_to_chorus, n);
		send_to_block(b, reverbL, reverbR, b->send_to_reverb, n);
	}
}
void ss_xg_block_process_insertion(SS_XGEffectBlock *b, float *iL, float *iR, int n) {
	ss_xg_block_runner_insert(b->runner, iL, iR, n);
}
