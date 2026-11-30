/*
 * xg_variation.c
 * The XG variation effect block. Port of upstream effects/xg/implementation/
 * variation.ts. The variation reuses the reverb/chorus programs (with
 * variation=true) and adds the variation-only programs (delays here; early
 * reflections, karaoke, modulation and distortion families land with their
 * DSP ports). Default type DELAY L,C,R; unknown types fall back to THRU.
 */
#include <stdlib.h>

#include "xg_dsp_creates.h"
#include "xg_variation_program.h"

#if __has_include(<spessasynth_core/xg_effect.h>)
#include <spessasynth_core/xg_effect.h>
#else
#include "spessasynth/synthesizer/dsp/xg_effect.h"
#endif

#define REV_MEM 27187
#define CHO_MEM 32768
#define VAR_MEM XG_VAR_MEMORY_SIZE

static const SS_XGEffectEntry XG_VARIATION_MAP[] = {
	{ 0x0000, ss_xg_no_effect_create, 0 },
	/* Reverb family (shared programs). */
	{ 0x0100, rev_hall1, REV_MEM },
	{ 0x0101, rev_hall2, REV_MEM },
	{ 0x0200, rev_room1, REV_MEM },
	{ 0x0201, rev_room2, REV_MEM },
	{ 0x0202, rev_room3, REV_MEM },
	{ 0x0300, rev_stage1, REV_MEM },
	{ 0x0301, rev_stage2, REV_MEM },
	{ 0x0400, rev_plate, REV_MEM },
	/* Delay family (variation-only). */
	{ 0x0500, ss_xg_delay_lcr_create, VAR_MEM },
	{ 0x0600, ss_xg_delay_lr_create, VAR_MEM },
	{ 0x0700, ss_xg_echo_create, VAR_MEM },
	{ 0x0800, ss_xg_cross_delay_create, VAR_MEM },
	/* Early reflection family (variation-only, category 2). */
	{ 0x0900, ss_xg_er1_create, VAR_MEM },
	{ 0x0901, ss_xg_er2_create, VAR_MEM },
	{ 0x0a00, ss_xg_gate_reverb_create, VAR_MEM },
	{ 0x0b00, ss_xg_reverse_gate_create, VAR_MEM },
	/* Karaoke family (variation-only, category 3). */
	{ 0x1400, ss_xg_karaoke1_create, VAR_MEM },
	{ 0x1401, ss_xg_karaoke2_create, VAR_MEM },
	{ 0x1402, ss_xg_karaoke3_create, VAR_MEM },
	/* Thru. */
	{ 0x4000, ss_xg_thru_create, 0 },
	/* Distortion family (variation-only, category 2). */
	{ 0x4900, ss_xg_distortion_create, 0 },
	{ 0x4a00, ss_xg_overdrive_create, 0 },
	{ 0x4b00, ss_xg_amp_sim_create, 0 },
	/* Chorus / celeste / flanger family (shared programs). */
	{ 0x4100, cho_chorus1, CHO_MEM },
	{ 0x4101, cho_chorus2, CHO_MEM },
	{ 0x4102, cho_chorus3, CHO_MEM },
	{ 0x4108, cho_chorus4, CHO_MEM },
	{ 0x4200, cho_celeste1, CHO_MEM },
	{ 0x4201, cho_celeste2, CHO_MEM },
	{ 0x4202, cho_celeste3, CHO_MEM },
	{ 0x4208, cho_celeste4, CHO_MEM },
	{ 0x4300, cho_flanger1, CHO_MEM },
	{ 0x4301, cho_flanger2, CHO_MEM },
	{ 0x4308, cho_flanger3, CHO_MEM },
	/* Phaser family (variation-only, category 1). */
	{ 0x4800, ss_xg_phaser1_create, 0 },
	{ 0x4808, ss_xg_phaser2_create, 0 },
	/* Category-0 modulation family (variation-only). */
	{ 0x4400, ss_xg_symphonic_create, VAR_MEM },
	{ 0x4500, ss_xg_rotary_create, VAR_MEM },
	{ 0x4600, ss_xg_tremolo_create, VAR_MEM },
	{ 0x4700, ss_xg_auto_pan_create, VAR_MEM },
	{ 0x4c00, ss_xg_three_band_eq_create, 0 },
	{ 0x4d00, ss_xg_two_band_eq_create, 0 },
	{ 0x4e00, ss_xg_auto_wah_create, 0 },
};

SS_XGEffectBlock *ss_xg_variation_block_new(double sample_rate, int max_buffer_size) {
	SS_XGEffectBlock *b = (SS_XGEffectBlock *)calloc(1, sizeof(*b));
	if(!b) return NULL;
	ss_xg_block_init(b, XG_VARIATION_MAP, sizeof(XG_VARIATION_MAP) / sizeof(XG_VARIATION_MAP[0]),
	                 ss_xg_thru_create, 0x0500, sample_rate, max_buffer_size, true);
	return b;
}

/* The insertion block runs the same processors as the variation block (EFFECT 2
 * list). Early reflections and PHASER 2 are variation-only; PHASER 2 falls back
 * to PHASER 1. Default type DISTORTION. */
static const SS_XGEffectEntry XG_INSERTION_MAP[] = {
	{ 0x0000, ss_xg_thru_create, 0 },
	{ 0x0100, rev_hall1, REV_MEM },
	{ 0x0101, rev_hall2, REV_MEM },
	{ 0x0200, rev_room1, REV_MEM },
	{ 0x0201, rev_room2, REV_MEM },
	{ 0x0202, rev_room3, REV_MEM },
	{ 0x0300, rev_stage1, REV_MEM },
	{ 0x0301, rev_stage2, REV_MEM },
	{ 0x0400, rev_plate, REV_MEM },
	{ 0x0500, ss_xg_delay_lcr_create, VAR_MEM },
	{ 0x0600, ss_xg_delay_lr_create, VAR_MEM },
	{ 0x0700, ss_xg_echo_create, VAR_MEM },
	{ 0x0800, ss_xg_cross_delay_create, VAR_MEM },
	{ 0x1400, ss_xg_karaoke1_create, VAR_MEM },
	{ 0x1401, ss_xg_karaoke2_create, VAR_MEM },
	{ 0x1402, ss_xg_karaoke3_create, VAR_MEM },
	{ 0x4100, cho_chorus1, CHO_MEM },
	{ 0x4101, cho_chorus2, CHO_MEM },
	{ 0x4102, cho_chorus3, CHO_MEM },
	{ 0x4108, cho_chorus4, CHO_MEM },
	{ 0x4200, cho_celeste1, CHO_MEM },
	{ 0x4201, cho_celeste2, CHO_MEM },
	{ 0x4202, cho_celeste3, CHO_MEM },
	{ 0x4208, cho_celeste4, CHO_MEM },
	{ 0x4300, cho_flanger1, CHO_MEM },
	{ 0x4301, cho_flanger2, CHO_MEM },
	{ 0x4308, cho_flanger3, CHO_MEM },
	{ 0x4400, ss_xg_symphonic_create, VAR_MEM },
	{ 0x4500, ss_xg_rotary_create, VAR_MEM },
	{ 0x4600, ss_xg_tremolo_create, VAR_MEM },
	{ 0x4700, ss_xg_auto_pan_create, VAR_MEM },
	{ 0x4800, ss_xg_phaser1_create, 0 },
	{ 0x4900, ss_xg_distortion_create, 0 },
	{ 0x4a00, ss_xg_overdrive_create, 0 },
	{ 0x4b00, ss_xg_amp_sim_create, 0 },
	{ 0x4c00, ss_xg_three_band_eq_create, 0 },
	{ 0x4d00, ss_xg_two_band_eq_create, 0 },
	{ 0x4e00, ss_xg_auto_wah_create, 0 },
};

SS_XGEffectBlock *ss_xg_insertion_block_new(double sample_rate, int max_buffer_size) {
	SS_XGEffectBlock *b = (SS_XGEffectBlock *)calloc(1, sizeof(*b));
	if(!b) return NULL;
	ss_xg_block_init(b, XG_INSERTION_MAP, sizeof(XG_INSERTION_MAP) / sizeof(XG_INSERTION_MAP[0]),
	                 ss_xg_thru_create, 0x4900, sample_rate, max_buffer_size, true);
	return b;
}