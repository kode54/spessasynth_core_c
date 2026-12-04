/*
 * auto_wah.c
 * Port of upstream effects/xg/implementation/dsp/effects/auto_wah.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>

#include "auto_wah.h"
#include "sweep_effect.h"
#include "drives.h"
#include "../blocks/drive_section.h"
#include "../conversion.h"
#include "../levels.h"
#include "../../../dsp/state_variable_filter.h"

#define DRIVE_STACK_GAIN (2039 * SS_XG_INPUT_LEVEL)
#define DRIVE_LEVEL (0.0191 / SS_XG_INPUT_LEVEL)
#define DRIVE_EDGE 120
#define DRIVE_OUTPUT_LOW_PASS 9000

typedef struct {
	SS_XGEffect base;
	SweepCommon sw;
	SS_DSPChamberlinBandPass filterLeft, filterRight;
	SS_XGDriveSection drive;
	bool driven;
	double driveLevel, damping;
} AutoWah;

static const int16_t AUTO_WAH_DEFAULTS[16] = { 70, 56, 39, 25, 0, 28, 66, 46, 64, 127, 0, 0, 0, 0, 0, 0 };
static const SS_XGParamRange AUTO_WAH_RANGES[] = {
	{3, 10, 120}, {9, 1, 127}, {5, 4, 40}, {6, 52, 76}, {7, 28, 58}, {8, 52, 76}, {-1, 0, 0}
};
static void auto_wah_update(SS_XGEffect *e) {
	AutoWah *t = (AutoWah *)e;
	ss_xg_sweep_update_begin(&t->sw, e->parameters);
	const int16_t *p = e->parameters;
	t->damping = 10.0 / p[3];
	/* The drive starts from silence when it comes on. */
	if(p[10] > 0 && !t->driven) ss_xg_drive_section_clear(&t->drive);
	t->driven = p[10] > 0;
	if(t->driven) {
		ss_xg_drive_section_set_drive(&t->drive, DRIVE_STACK_GAIN * ss_xg_drive_gain(p[10]),
		                              ss_xg_edge_factor(DRIVE_EDGE));
		t->driveLevel = DRIVE_LEVEL * ss_xg_drive_compensation(p[10]);
	}
}
static void auto_wah_render(SS_XGEffect *e, const float *iL, const float *iR, float *oL, float *oR, int n) {
	AutoWah *t = (AutoWah *)e;
	for(int i = 0; i < n; i++) {
		const double l = ss_xg_input_eq_process_left(&t->sw.eq, iL[i]);
		const double r = ss_xg_input_eq_process_right(&t->sw.eq, iR[i]);
		const double f = ss_xg_wah_cutoff(t->sw.bottom + t->sw.span * fabs(ss_dsp_lfo_process(&t->sw.lfo)));
		/* The band pass follows the sweep every sample, designed once for both sides. */
		ss_dsp_chamberlin_set(&t->filterLeft, f, t->damping);
		ss_dsp_svf_follow(&t->filterRight.svf, &t->filterLeft.svf);
		const double wahLeft = l * e->dry + ss_dsp_svf_process(&t->filterLeft.svf, l) * e->wet;
		const double wahRight = r * e->dry + ss_dsp_svf_process(&t->filterRight.svf, r) * e->wet;
		if(t->driven) {
			const double d = e->wet * (t->driveLevel * ss_xg_drive_section_process(&t->drive, wahLeft, wahRight));
			oL[i] = (float)(t->drive.left * e->dry + d);
			oR[i] = (float)(t->drive.right * e->dry + d);
		} else {
			oL[i] = (float)wahLeft;
			oR[i] = (float)wahRight;
		}
	}
}
static void auto_wah_clear(SS_XGEffect *e) {
	AutoWah *t = (AutoWah *)e;
	ss_xg_sweep_clear(&t->sw);
	ss_dsp_svf_clear(&t->filterLeft.svf);
	ss_dsp_svf_clear(&t->filterRight.svf);
	ss_xg_drive_section_clear(&t->drive);
}
static void auto_wah_destroy(SS_XGEffect *e) {
	ss_xg_drive_section_free(&((AutoWah *)e)->drive);
	free(e);
}
SS_XGEffect *ss_xg_auto_wah_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock block) {
	AutoWah *t = (AutoWah *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	ss_xg_effect_init(&t->base, sr, m, block);
	t->base.type = 0x4E00;
	t->base.defaults = AUTO_WAH_DEFAULTS;
	t->base.ranges = AUTO_WAH_RANGES;
	t->base.mix_law = SS_XG_MIX_EQUAL_POWER;
	t->base.update = auto_wah_update; t->base.render = auto_wah_render;
	t->base.clear = auto_wah_clear; t->base.destroy = auto_wah_destroy;
	ss_xg_sweep_init(&t->sw, sr);
	ss_dsp_chamberlin_init(&t->filterLeft, sr, SS_XG_GRID_RATE);
	ss_dsp_chamberlin_init(&t->filterRight, sr, SS_XG_GRID_RATE);
	ss_xg_drive_section_init(&t->drive, sr);
	/* DISTORTION's voicing with the input high pass fitted at 23 Hz. */
	const SS_XGDriveVoicing voicing = { 23, SS_XG_DISTORTION_VOICING.inputLowPass,
		SS_XG_DISTORTION_VOICING.outputQ, SS_XG_DISTORTION_VOICING.outputGain };
	ss_xg_drive_section_set_voicing(&t->drive, &voicing, DRIVE_OUTPUT_LOW_PASS);
	ss_dsp_fo_low_shelf_plateau(&t->drive.shelf, 227, 6.4);
	ss_dsp_svf_peaking(&t->drive.mid, 2800, 1, 10);
	t->driven = false; t->driveLevel = 0; t->damping = 1;
	ss_xg_effect_reset(&t->base);
	return &t->base;
}
