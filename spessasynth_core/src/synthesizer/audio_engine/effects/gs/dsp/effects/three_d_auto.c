/*
 * three_d_auto.c
 * 3D Auto (0x0170) — the Sound Canvas VA model. Port of upstream
 * effects/gs/implementation/dsp/effects/three_d_auto.ts: a source turning
 * around the listener.  Parameters: 1 azimuth (where it stops), 2 speed
 * (Rate1 column, turns per second), 3 clockwise, 4 turn, 15 output (speaker,
 * phones), 20 level.  EFX control source 1 modulates the speed, source 2
 * switches the turning (in steps of 64).  Turned off, it runs on until it
 * reaches the azimuth.  The SC-88Pro honors the direction (SC-VA does not).
 */

#include "three_d.h"
#include "../glue.h"
#include "../conversion.h"

static const uint8_t TD_DEFAULTS[20] = {
	0x40, 0x19, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7f
};

static void td_update(SS_ThreeDFX *e) {
	const uint8_t *p = e->parameters;
	ss_gs_output_mode_3d_set_phones(&e->output, p[14] == 1);
	e->gain = ss_efx_level_gain(p[19]) * SS_EFX_STAGE_GAIN;
	ss_gs_positioner_3d_set_azimuth(&e->positioner, ss_efx_azimuth(p[0]), e->resetting);
	ss_gs_positioner_3d_set_speed(&e->positioner, ss_efx_rate1(ss_three_d_controlled(e, 0, 1)), p[2] == 1);
	const int turning = p[3] + (int)trunc((double)e->control[1] / 64.0);
	const int clamped = turning < 0 ? 0 : turning > 1 ? 1 : turning;
	ss_gs_positioner_3d_set_turning(&e->positioner, clamped == 1);
}

SS_InsertionProcessor *ss_insertion_three_d_auto_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_ThreeDFX *e = (SS_ThreeDFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	if(!ss_three_d_init(e, type, sample_rate, TD_DEFAULTS, td_update)) {
		free(e);
		return NULL;
	}
	/* The clockwise and the turn are two-way switches. */
	e->param_max[2] = 1;
	e->param_max[3] = 1;
	e->base.reset(&e->base);
	return &e->base;
}
