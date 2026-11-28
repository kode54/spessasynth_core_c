/*
 * crosstalk_3d.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/crosstalk_3d.ts.
 */
#include "crosstalk_3d.h"

/* The fixed set: a direction tuned for 90 degrees (between the positioner's 84 and 96, with its own far taps). */
static const SS_GS_HRTFSet CROSSTALK = {
	1.53125, -0.4453125, 0.28125, 0.7421875, 0.109375, 22, 0.046875, 27
};

void ss_gs_crosstalk_3d_init(SS_GS_Crosstalk3D *c, double sample_rate) {
	ss_gs_hrtf_pair_init(&c->first, sample_rate, CROSSTALK);
	ss_gs_hrtf_pair_init(&c->second, sample_rate, CROSSTALK);
	ss_gs_output_mode_3d_init(&c->output, sample_rate, 18, false);
	c->left = c->right = 0;
}

void ss_gs_crosstalk_3d_set_phones(SS_GS_Crosstalk3D *c, bool phones) {
	ss_gs_output_mode_3d_set_phones(&c->output, phones);
}

void ss_gs_crosstalk_3d_process(SS_GS_Crosstalk3D *c, double a, double b) {
	ss_gs_hrtf_pair_process(&c->first, a);
	ss_gs_hrtf_pair_process(&c->second, b);
	ss_gs_output_mode_3d_process(&c->output, c->first.near + c->second.far,
		c->first.far + c->second.near);
	c->left = c->output.left;
	c->right = c->output.right;
}

void ss_gs_crosstalk_3d_clear(SS_GS_Crosstalk3D *c) {
	ss_gs_hrtf_pair_clear(&c->first);
	ss_gs_hrtf_pair_clear(&c->second);
	ss_gs_output_mode_3d_clear(&c->output);
	c->left = c->right = 0;
}

void ss_gs_crosstalk_3d_free(SS_GS_Crosstalk3D *c) {
	ss_gs_hrtf_pair_free(&c->first);
	ss_gs_hrtf_pair_free(&c->second);
	ss_gs_output_mode_3d_free(&c->output);
}
