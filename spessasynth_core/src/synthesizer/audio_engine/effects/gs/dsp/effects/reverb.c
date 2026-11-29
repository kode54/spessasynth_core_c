/*
 * reverb.c
 * Reverb (0x0155) — the Sound Canvas VA model.  Port of upstream
 * effects/gs/implementation/dsp/effects/reverb.ts: L+R through the mono mix
 * into the reverb block, then per side the balance (with the level in it) and
 * the 2-band EQ.  Parameters: 1 type (Room 1, Room 2, Stage 1, Stage 2, Hall
 * 1, Hall 2), 2 pre delay (PreDly column), 3 time, 4 HF damp (HF column), 16
 * balance, 17 low gain, 18 high gain, 20 level.  EFX control source 1
 * modulates the time, source 2 the balance.
 */

#include "../insertion_internal.h"
#include "../conversion.h"
#include "../glue.h"
#include "../blocks/reverb.h"
#include "reverb_effect.h"

typedef struct {
	SS_ReverbFX base;
	SS_GSReverb reverb;
} SS_ReverbBlockFX;

static const uint8_t REVERB_DEFAULTS[20] = {
	0x03, 0x70, 0x78, 0x68, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x40, 0x00, 0x7f
};

static void reverb_update(SS_ReverbFX *self) {
	SS_ReverbBlockFX *e = (SS_ReverbBlockFX *)self;
	const uint8_t *p = self->parameters;
	ss_gs_reverb_set_type(&e->reverb, p[0]);
	ss_gs_reverb_set_pre_delay(&e->reverb, ss_efx_pre_delay(p[1]));
	ss_gs_reverb_set_time(&e->reverb, ss_efx_reverb_time(ss_efx_reverb_controlled(self, 0, 2)));
	ss_gs_reverb_set_damping(&e->reverb, ss_efx_hf_damp(p[3]));
	ss_efx_reverb_effect_set_output(self, ss_efx_reverb_controlled(self, 1, 15),
		ss_efx_level_gain(p[19]) * SS_EFX_STAGE_GAIN);
}

static void reverb_clear_block(void *r) { ss_gs_reverb_clear((SS_GSReverb *)r); }
static void reverb_process_block(void *r, double x) { ss_gs_reverb_process((SS_GSReverb *)r, x); }
static void reverb_free_block(void *r) { ss_gs_reverb_free((SS_GSReverb *)r); }

SS_InsertionProcessor *ss_insertion_reverb_create(uint32_t type,
	uint32_t sample_rate, uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_ReverbBlockFX *e = (SS_ReverbBlockFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	ss_efx_reverb_effect_init(&e->base, type, sample_rate, REVERB_DEFAULTS, 1);
	ss_gs_reverb_init(&e->reverb, (double)sample_rate);
	e->base.reverb = &e->reverb;
	e->base.update = reverb_update;
	e->base.rev_process = reverb_process_block;
	e->base.rev_clear = reverb_clear_block;
	e->base.rev_free = reverb_free_block;
	e->base.param_max[0] = 5;
	e->base.base.reset(&e->base.base);
	return &e->base.base;
}
