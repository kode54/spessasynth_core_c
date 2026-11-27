/*
 * xg_effect.h
 * The Yamaha XG effect framework. Port of upstream effects/xg/implementation/
 * {effect,effect_processor}.ts: a stereo effect processor (reverb, chorus,
 * variation and insertion all use it) and a block that owns a map of
 * processors, a shared delay memory and the output buffers, and does the
 * mixing/routing. XG effects are stereo, unlike the GS mono chain.
 */
#ifndef SS_XG_EFFECT_H
#define SS_XG_EFFECT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The raw stereo DSP for one XG effect type. process OVERWRITES the output;
 * is_insertion honors a Dry/Wet parameter, system mode is wet-only. */
typedef struct SS_XGEffectProcessor {
	uint32_t type; /* MSB<<8 | LSB */
	void (*reset)(struct SS_XGEffectProcessor *self);
	/* value is 14-bit for two-byte params, 7-bit for single-byte. */
	void (*set_parameter)(struct SS_XGEffectProcessor *self, int param, int value);
	void (*process)(struct SS_XGEffectProcessor *self,
	                const float *input_left, const float *input_right,
	                float *output_left, float *output_right,
	                int sample_count, bool is_insertion);
	void (*free)(struct SS_XGEffectProcessor *self);
} SS_XGEffectProcessor;

/* Creates a processor; memory is the block's shared delay memory, variation
 * true for the variation/insertion blocks. */
typedef SS_XGEffectProcessor *(*SS_XGEffectCreate)(double sample_rate,
                                                   int max_buffer_size,
                                                   float *memory,
                                                   bool variation);

typedef struct {
	uint32_t type;
	SS_XGEffectCreate create;
	size_t memory_size; /* delay samples needed at 44.1 kHz */
} SS_XGEffectEntry;

/* A block: reverb, chorus, variation or one insertion unit. */
typedef struct {
	const SS_XGEffectEntry *entries;
	size_t entry_count;
	SS_XGEffectCreate fallback;
	uint32_t default_type;
	uint32_t type;
	SS_XGEffectProcessor *processor;
	float *memory;
	size_t memory_length;
	float *output_left;
	float *output_right;
	int max_buffer_size;
	double sample_rate;
	bool variation;
	bool owns_processor;
	/* System-effect mixing (reverb/chorus): return gain and equal-power pan. */
	int return_level;
	int pan;
	/* Wet output sent to the next system effect (gain = send/64). Chorus has
	 * send_to_reverb; variation has both. Default 0 (no feed). */
	int send_to_reverb;
	int send_to_chorus;
	/* Variation/insertion routing. */
	int part_number;
	int connection; /* 0 insertion, 1 system */
	int dry_level;
} SS_XGEffectBlock;

/* Allocate a block with an empty type map (Thru fallback); the DSP type maps
 * are installed by the XG effect port. */
SS_XGEffectBlock *ss_xg_block_new(double sample_rate, int max_buffer_size, bool variation);
void ss_xg_block_destroy(SS_XGEffectBlock *b);

void ss_xg_block_init(SS_XGEffectBlock *b, const SS_XGEffectEntry *entries,
                      size_t entry_count, SS_XGEffectCreate fallback,
                      uint32_t default_type, double sample_rate,
                      int max_buffer_size, bool variation);
void ss_xg_block_free(SS_XGEffectBlock *b);
void ss_xg_block_set_type(SS_XGEffectBlock *b, uint32_t type);
void ss_xg_block_reset(SS_XGEffectBlock *b);
void ss_xg_block_set_parameter(SS_XGEffectBlock *b, int param, int value);

/* The two universal processors. */
SS_XGEffectProcessor *ss_xg_no_effect_create(double sr, int max_buf, float *memory, bool variation);
SS_XGEffectProcessor *ss_xg_thru_create(double sr, int max_buf, float *memory, bool variation);

/* The XG reverb block (17 S-YXG50 reverb types). */
SS_XGEffectBlock *ss_xg_reverb_block_new(double sample_rate, int max_buffer_size);

/* The XG chorus block (17 S-YXG50 chorus/celeste/flanger types). */
SS_XGEffectBlock *ss_xg_chorus_block_new(double sample_rate, int max_buffer_size);

/* The XG variation block (reverb/chorus/delay families; default DELAY L,C,R). */
SS_XGEffectBlock *ss_xg_variation_block_new(double sample_rate, int max_buffer_size);

/* The XG insertion block (EFFECT 2 list; default DISTORTION). */
SS_XGEffectBlock *ss_xg_insertion_block_new(double sample_rate, int max_buffer_size);

#ifdef __cplusplus
}
#endif

#endif /* SS_XG_EFFECT_H */