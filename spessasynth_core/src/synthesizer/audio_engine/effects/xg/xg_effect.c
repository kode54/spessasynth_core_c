/*
 * xg_effect.c
 * The Yamaha XG effect framework. Port of upstream effects/xg/implementation/
 * {effect,effect_processor}.ts and dsp/no_effect.ts.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#if __has_include(<spessasynth_core/xg_effect.h>)
#include <spessasynth_core/xg_effect.h>
#else
#include "spessasynth/synthesizer/dsp/xg_effect.h"
#endif

#define XG_DSP_SAMPLE_RATE 44100.0

static size_t xg_memory_size(double sr, size_t size) {
	size_t length = (size_t)ceil((size * sr) / XG_DSP_SAMPLE_RATE);
	size_t pow2 = 1;
	while(pow2 < length) pow2 <<= 1;
	return pow2;
}

static SS_XGEffectProcessor *xg_create_type(SS_XGEffectBlock *b, uint32_t type) {
	for(size_t i = 0; i < b->entry_count; i++)
		if(b->entries[i].type == type)
			return b->entries[i].create(b->sample_rate, b->max_buffer_size, b->memory, b->variation);
	/* Fall back to the category (MSB), then the fallback processor. */
	for(size_t i = 0; i < b->entry_count; i++)
		if(b->entries[i].type == (type & 0xff00))
			return b->entries[i].create(b->sample_rate, b->max_buffer_size, b->memory, b->variation);
	if(b->fallback)
		return b->fallback(b->sample_rate, b->max_buffer_size, b->memory, b->variation);
	return NULL;
}

SS_XGEffectBlock *ss_xg_block_new(double sample_rate, int max_buffer_size, bool variation) {
	SS_XGEffectBlock *b = (SS_XGEffectBlock *)calloc(1, sizeof(*b));
	if(!b) return NULL;
	ss_xg_block_init(b, NULL, 0, ss_xg_thru_create, 0x0000, sample_rate, max_buffer_size, variation);
	return b;
}

void ss_xg_block_destroy(SS_XGEffectBlock *b) {
	if(!b) return;
	ss_xg_block_free(b);
	free(b);
}

void ss_xg_block_init(SS_XGEffectBlock *b, const SS_XGEffectEntry *entries,
                      size_t entry_count, SS_XGEffectCreate fallback,
                      uint32_t default_type, double sample_rate,
                      int max_buffer_size, bool variation) {
	memset(b, 0, sizeof(*b));
	b->entries = entries;
	b->entry_count = entry_count;
	b->fallback = fallback;
	b->default_type = default_type;
	b->sample_rate = sample_rate;
	b->max_buffer_size = max_buffer_size;
	b->variation = variation;
	b->return_level = 64;
	b->pan = 64;
	b->dry_level = 127;

	size_t mem = xg_memory_size(sample_rate, fallback ? 0 : 0);
	for(size_t i = 0; i < entry_count; i++) {
		size_t m = xg_memory_size(sample_rate, entries[i].memory_size);
		if(m > mem) mem = m;
	}
	if(mem < 1) mem = 1;
	b->memory_length = mem;
	b->memory = (float *)calloc(mem, sizeof(float));
	b->output_left = (float *)calloc(max_buffer_size, sizeof(float));
	b->output_right = (float *)calloc(max_buffer_size, sizeof(float));

	b->type = default_type;
	b->processor = xg_create_type(b, default_type);
	b->owns_processor = true;
	if(b->processor) b->processor->reset(b->processor);
}

void ss_xg_block_free(SS_XGEffectBlock *b) {
	if(b->owns_processor && b->processor && b->processor->free)
		b->processor->free(b->processor);
	free(b->memory);
	free(b->output_left);
	free(b->output_right);
	b->memory = NULL;
	b->output_left = b->output_right = NULL;
	b->processor = NULL;
}

void ss_xg_block_set_type(SS_XGEffectBlock *b, uint32_t type) {
	if(b->owns_processor && b->processor && b->processor->free)
		b->processor->free(b->processor);
	b->type = type;
	b->processor = xg_create_type(b, type);
	b->owns_processor = true;
	if(b->processor) b->processor->reset(b->processor);
}

void ss_xg_block_reset(SS_XGEffectBlock *b) {
	ss_xg_block_set_type(b, b->default_type);
	b->return_level = 64;
	b->pan = 64;
	b->send_to_reverb = 0;
	b->send_to_chorus = 0;
}

void ss_xg_block_set_parameter(SS_XGEffectBlock *b, int param, int value) {
	if(b->processor && b->processor->set_parameter)
		b->processor->set_parameter(b->processor, param, value);
}

/* ── NoEffect: silence ───────────────────────────────────────────────────── */

static void no_effect_reset(SS_XGEffectProcessor *self) { (void)self; }
static void no_effect_set(SS_XGEffectProcessor *self, int p, int v) { (void)self; (void)p; (void)v; }
static void no_effect_process(SS_XGEffectProcessor *self,
                              const float *iL, const float *iR,
                              float *oL, float *oR, int n, bool ins) {
	(void)self; (void)iL; (void)iR; (void)ins;
	memset(oL, 0, (size_t)n * sizeof(float));
	memset(oR, 0, (size_t)n * sizeof(float));
}
static void no_effect_free(SS_XGEffectProcessor *self) { free(self); }

SS_XGEffectProcessor *ss_xg_no_effect_create(double sr, int max_buf, float *memory, bool variation) {
	(void)sr; (void)max_buf; (void)memory; (void)variation;
	SS_XGEffectProcessor *p = (SS_XGEffectProcessor *)calloc(1, sizeof(*p));
	if(!p) return NULL;
	p->type = 0x0000;
	p->reset = no_effect_reset;
	p->set_parameter = no_effect_set;
	p->process = no_effect_process;
	p->free = no_effect_free;
	return p;
}

/* ── Thru: pass the input through ────────────────────────────────────────── */

static void thru_reset(SS_XGEffectProcessor *self) { (void)self; }
static void thru_set(SS_XGEffectProcessor *self, int p, int v) { (void)self; (void)p; (void)v; }
static void thru_process(SS_XGEffectProcessor *self,
                         const float *iL, const float *iR,
                         float *oL, float *oR, int n, bool ins) {
	(void)self;
	if(ins) {
		/* Thru is bypass, not disabled */
		memcpy(oL, iL, (size_t)n * sizeof(float));
		memcpy(oR, iR, (size_t)n * sizeof(float));
	} else {
		/* As a system effect, upstream's THRU outputs silence. */
		memset(oL, 0, (size_t)n * sizeof(float));
		memset(oR, 0, (size_t)n * sizeof(float));
	}
}
static void thru_free(SS_XGEffectProcessor *self) { free(self); }

SS_XGEffectProcessor *ss_xg_thru_create(double sr, int max_buf, float *memory, bool variation) {
	(void)sr; (void)max_buf; (void)memory; (void)variation;
	SS_XGEffectProcessor *p = (SS_XGEffectProcessor *)calloc(1, sizeof(*p));
	if(!p) return NULL;
	p->type = 0x0000;
	p->reset = thru_reset;
	p->set_parameter = thru_set;
	p->process = thru_process;
	p->free = thru_free;
	return p;
}