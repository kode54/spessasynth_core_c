/*
 * gate_reverb.c
 * Gate Reverb (0x0156) — the Sound Canvas VA model.  Port of upstream
 * effects/gs/implementation/dsp/effects/gate_reverb.ts: L+R through the mono
 * mix into the gate reverb block, then per side the balance (with the level
 * in it) and the 2-band EQ.  Parameters: 1 type (Normal, Reverse, Sweep 1,
 * Sweep 2), 2 pre delay (PreDly column), 3 gate time (5 to 500 ms in 5 ms
 * steps), 16 balance, 17 low gain, 18 high gain, 20 level.  EFX control
 * source 1 modulates the balance, source 2 the level.
 */

#include "../insertion_internal.h"
#include "../conversion.h"
#include "../glue.h"
#include "../blocks/gate_reverb.h"
#include "reverb_effect.h"

typedef struct {
	SS_ReverbFX base;
	SS_GSGateReverb reverb;
} SS_GateReverbBlockFX;

static const uint8_t GATE_REVERB_DEFAULTS[20] = {
	0x00, 0x05, 0x0c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x2a, 0x40, 0x3d, 0x00, 0x70
};

static void gate_reverb_update(SS_ReverbFX *self) {
	SS_GateReverbBlockFX *e = (SS_GateReverbBlockFX *)self;
	const uint8_t *p = self->parameters;
	ss_gs_gate_reverb_set_pattern(&e->reverb, p[0]);
	ss_gs_gate_reverb_set_pre_delay(&e->reverb, ss_efx_pre_delay(p[1]));
	ss_gs_gate_reverb_set_gate_time(&e->reverb, 5.0 * (fmin((double)p[2], 99.0) + 1.0));
	/* The pre delay read's 127/128. */
	ss_efx_reverb_effect_set_output(self, ss_efx_reverb_controlled(self, 0, 15),
		ss_efx_level_gain(ss_efx_reverb_controlled(self, 1, 19)) * SS_EFX_STAGE_GAIN);
}

static void gate_reverb_clear_block(void *r) { ss_gs_gate_reverb_clear((SS_GSGateReverb *)r); }
static void gate_reverb_process_block(void *r, double x) { ss_gs_gate_reverb_process((SS_GSGateReverb *)r, x); }
static void gate_reverb_free_block(void *r) { ss_gs_gate_reverb_free((SS_GSGateReverb *)r); }

SS_InsertionProcessor *ss_insertion_gate_reverb_create(uint32_t type,
	uint32_t sample_rate, uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_GateReverbBlockFX *e = (SS_GateReverbBlockFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	ss_efx_reverb_effect_init(&e->base, type, sample_rate, GATE_REVERB_DEFAULTS, 127.0 / 128.0);
	ss_gs_gate_reverb_init(&e->reverb, (double)sample_rate);
	e->base.reverb = &e->reverb;
	e->base.update = gate_reverb_update;
	e->base.rev_process = gate_reverb_process_block;
	e->base.rev_clear = gate_reverb_clear_block;
	e->base.rev_free = gate_reverb_free_block;
	e->base.param_max[0] = 3;
	e->base.base.reset(&e->base.base);
	return &e->base.base;
}
