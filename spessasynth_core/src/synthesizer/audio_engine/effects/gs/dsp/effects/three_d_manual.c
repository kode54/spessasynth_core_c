/*
 * three_d_manual.c
 * 3D Manual (0x0171) — the Sound Canvas VA model. Port of upstream
 * effects/gs/implementation/dsp/effects/three_d_manual.ts: a source at a
 * fixed azimuth.  Parameters: 1 azimuth (Azim column), 15 output (speaker,
 * phones), 20 level.  EFX control source 1 moves the azimuth, source 2 the
 * level.
 */

#include "three_d.h"
#include "../glue.h"
#include "../conversion.h"

static const uint8_t TD_DEFAULTS[20] = {
	0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7f
};

static void td_update(SS_ThreeDFX *e) {
	ss_gs_output_mode_3d_set_phones(&e->output, e->parameters[14] == 1);
	e->gain = ss_efx_level_gain(ss_three_d_controlled(e, 1, 19)) * SS_EFX_STAGE_GAIN;
	ss_gs_positioner_3d_set_azimuth(&e->positioner,
		ss_efx_azimuth(ss_three_d_controlled(e, 0, 0)), e->resetting);
}

SS_InsertionProcessor *ss_insertion_three_d_manual_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_ThreeDFX *e = (SS_ThreeDFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	if(!ss_three_d_init(e, type, sample_rate, TD_DEFAULTS, td_update)) {
		free(e);
		return NULL;
	}
	e->base.reset(&e->base);
	return &e->base;
}
