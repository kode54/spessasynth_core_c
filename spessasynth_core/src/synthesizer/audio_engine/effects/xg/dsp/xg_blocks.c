/*
 * xg_blocks.c
 * Port of upstream effects/xg/implementation/{system_effect,reverb,chorus,variation,insertion}.ts.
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

static void mix_system_effect(SS_XGUnit *u, float *oL, float *oR, int startIndex, int n) {
	const double gain = (RETURN_GAIN * u->return_level) / 64.0;
	int pan = u->pan < 1 ? 1 : (u->pan > 127 ? 127 : u->pan);
	const double realPan = (pan - 1) / 126.0;
	const double gainLeft = cos((M_PI / 2) * realPan) * gain;
	const double gainRight = sin((M_PI / 2) * realPan) * gain;
	for(int i = 0; i < n; i++) {
		oL[startIndex + i] += (float)(u->runner.output_left[i] * gainLeft);
		oR[startIndex + i] += (float)(u->runner.output_right[i] * gainRight);
	}
}
static void send_to_block(SS_XGUnit *u, float *iL, float *iR, int level, int n) {
	if(level == 0 || !iL || !iR) return;
	const double gain = (SEND_GAIN * level) / 64.0;
	for(int i = 0; i < n; i++) {
		iL[i] += (float)(u->runner.output_left[i] * gain);
		iR[i] += (float)(u->runner.output_right[i] * gain);
	}
}

static SS_XGUnit *unit_new(double sr, int maxBuf, SS_XGBlock kind,
                           const SS_XGEffectEntry *entries, size_t count,
                           uint32_t default_type, uint32_t fallback_type) {
	SS_XGUnit *u = (SS_XGUnit *)calloc(1, sizeof(*u));
	if(!u) return NULL;
	ss_xg_block_runner_init(&u->runner, kind, entries, count, default_type, fallback_type, sr, maxBuf);
	u->kind = kind;
	u->return_level = 64; u->pan = 64;
	u->send_to_reverb = 0; u->send_to_chorus = 0;
	u->part = 127;
	u->insertion = true;
	return u;
}
SS_XGUnit *ss_xg_reverb_unit_new(double sr, int maxBuf) {
	return unit_new(sr, maxBuf, SS_XG_BLOCK_REVERB, SS_XG_REVERB_TYPES, SS_XG_REVERB_TYPE_COUNT, 0x0100, 0x0000);
}
SS_XGUnit *ss_xg_chorus_unit_new(double sr, int maxBuf) {
	return unit_new(sr, maxBuf, SS_XG_BLOCK_CHORUS, SS_XG_CHORUS_TYPES, SS_XG_CHORUS_TYPE_COUNT, 0x4100, 0x0000);
}
SS_XGUnit *ss_xg_variation_unit_new(double sr, int maxBuf) {
	return unit_new(sr, maxBuf, SS_XG_BLOCK_VARIATION, SS_XG_VARIATION_TYPES, SS_XG_VARIATION_TYPE_COUNT, 0x0500, 0x4000);
}
SS_XGUnit *ss_xg_insertion_unit_new(double sr, int maxBuf) {
	return unit_new(sr, maxBuf, SS_XG_BLOCK_INSERTION, SS_XG_INSERTION_TYPES, SS_XG_INSERTION_TYPE_COUNT, 0x4900, 0x0000);
}
void ss_xg_unit_free(SS_XGUnit *u) {
	if(!u) return;
	ss_xg_block_runner_free(&u->runner);
	free(u);
}

void ss_xg_unit_set_type(SS_XGUnit *u, uint32_t type) { ss_xg_block_runner_set_type(&u->runner, type); }
uint32_t ss_xg_unit_get_type(const SS_XGUnit *u) { return ss_xg_block_runner_get_type(&u->runner); }
void ss_xg_unit_set_parameter(SS_XGUnit *u, int param, int value) {
	/* The chorus block takes parameters 1-9 and drops writes to 10-16. */
	if(u->kind == SS_XG_BLOCK_CHORUS && param >= 9) return;
	ss_xg_block_runner_set_parameter(&u->runner, param, value);
}
void ss_xg_unit_clear(SS_XGUnit *u) { ss_xg_block_runner_clear(&u->runner); }
void ss_xg_unit_reset(SS_XGUnit *u) {
	ss_xg_block_runner_reset(&u->runner);
	u->return_level = 64; u->pan = 64;
	u->send_to_reverb = 0; u->send_to_chorus = 0;
	if(u->kind == SS_XG_BLOCK_VARIATION) { u->insertion = true; u->part = 127; }
	if(u->kind == SS_XG_BLOCK_INSERTION) u->part = 127;
}
void ss_xg_unit_set_part(SS_XGUnit *u, int part) {
	/* The block stands still without a part, so its old echo would play on with the next. */
	if(part != u->part && (u->kind == SS_XG_BLOCK_INSERTION ||
	   (u->kind == SS_XG_BLOCK_VARIATION && u->insertion)))
		ss_xg_unit_clear(u);
	u->part = part;
}
void ss_xg_unit_set_insertion(SS_XGUnit *u, bool insertion) {
	if(insertion != u->insertion) ss_xg_unit_clear(u);
	u->insertion = insertion;
}

void ss_xg_unit_process_system(SS_XGUnit *u, const float *iL, const float *iR,
                               float *oL, float *oR, int startIndex, int n,
                               float *chorusL, float *chorusR, float *reverbL, float *reverbR) {
	ss_xg_block_runner_run(&u->runner, iL, iR, n, false);
	mix_system_effect(u, oL, oR, startIndex, n);
	if(u->kind == SS_XG_BLOCK_CHORUS) {
		send_to_block(u, reverbL, reverbR, u->send_to_reverb, n);
	} else if(u->kind == SS_XG_BLOCK_VARIATION) {
		send_to_block(u, chorusL, chorusR, u->send_to_chorus, n);
		send_to_block(u, reverbL, reverbR, u->send_to_reverb, n);
	}
}
void ss_xg_unit_process_insertion(SS_XGUnit *u, float *iL, float *iR, int n) {
	ss_xg_block_runner_insert(&u->runner, iL, iR, n);
}
