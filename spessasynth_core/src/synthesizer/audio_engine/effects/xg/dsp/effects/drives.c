/*
 * drives.c
 * Port of upstream effects/xg/implementation/dsp/effects/drives.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>

#include "drives.h"
#include "../conversion.h"
#include "../levels.h"
#include "../../../dsp/first_order_filter.h"
#include "../../../dsp/svf_section.h"

#define STACK_GAIN (2034 * SS_XG_INPUT_LEVEL)
#define STACK_LEVEL (0.1326 / SS_XG_INPUT_LEVEL)

const SS_XGDriveVoicing SS_XG_DISTORTION_VOICING = { 20, 10000, 0.7, 1 };
static const SS_XGDriveVoicing OVERDRIVE_VOICING = { 50, 3200, 0.7, 1 };

/* ── The noise gate (insertion blocks only) ──────────────────────────────── */

#define GATE_CLOSED pow(10.0, -64.3 / 20)
#define GATE_OPEN pow(10.0, -57.7 / 20)

typedef struct {
	unsigned holdLength;
	double release, attack, envelope, gain;
	unsigned hold;
} NoiseGate;

static void gate_init(NoiseGate *g, double sr) {
	g->holdLength = (unsigned)lround(0.032 * sr);
	g->release = 1 - pow(10.0, -101.0 / 20 / sr);
	g->attack = 1 - exp(-1 / (0.001 * sr));
	g->envelope = 0; g->hold = 0; g->gain = 0;
}
static double gate_process(NoiseGate *g, double x) {
	const double level = fabs(x);
	if(level >= g->envelope) {
		g->envelope = level;
		g->hold = g->holdLength;
	} else if(g->hold > 0) {
		g->hold--;
	} else {
		g->envelope += (level - g->envelope) * g->release;
		if(g->envelope < SS_DSP_FLUSH) g->envelope = 0;
	}
	const double target = fmax(0, fmin(1, (g->envelope - GATE_CLOSED) / (GATE_OPEN - GATE_CLOSED)));
	g->gain = target > g->gain ? g->gain + (target - g->gain) * g->attack : target;
	return g->gain;
}
static void gate_clear(NoiseGate *g) { g->envelope = 0; g->hold = 0; g->gain = 0; }

/* ── The drive base ──────────────────────────────────────────────────────── */

typedef struct {
	SS_XGEffect base;
	SS_XGDriveSection section;
	NoiseGate gate;
	bool gated;
	double output;
} DriveEffect;

static void drive_render(SS_XGEffect *e, const float *iL, const float *iR, float *oL, float *oR, int n) {
	DriveEffect *t = (DriveEffect *)e;
	for(int i = 0; i < n; i++) {
		const double y = ss_xg_drive_section_process(&t->section, iL[i], iR[i]);
		const double gateGain = t->gated ? gate_process(&t->gate, SS_XG_INPUT_LEVEL * t->section.detector) : 1;
		const double w = gateGain * t->output * y;
		oL[i] = (float)(t->section.left * e->dry + w);
		oR[i] = (float)(t->section.right * e->dry + w);
	}
}
static void drive_clear(SS_XGEffect *e) {
	DriveEffect *t = (DriveEffect *)e;
	ss_xg_drive_section_clear(&t->section);
	gate_clear(&t->gate);
}
static void drive_destroy(SS_XGEffect *e) {
	ss_xg_drive_section_free(&((DriveEffect *)e)->section);
	free(e);
}
static void drive_update_drive(DriveEffect *t, int drive, int output, int edge, int lowPass,
                               const SS_XGDriveVoicing *voicing) {
	ss_xg_drive_section_set_drive(&t->section, STACK_GAIN * ss_xg_drive_gain(drive), ss_xg_edge_factor(edge));
	ss_xg_drive_section_set_voicing(&t->section, voicing, ss_xg_eq_frequency(lowPass));
	t->output = STACK_LEVEL * ss_xg_level_gain(output) * ss_xg_drive_compensation(drive) * t->base.wet;
}
static void drive_base_init(DriveEffect *t, double sr, SS_DSPDelayMemory *m, SS_XGBlock block,
                            uint32_t type, const int16_t *defaults, const SS_XGParamRange *ranges) {
	ss_xg_effect_init(&t->base, sr, m, block);
	t->base.type = type;
	t->base.defaults = defaults;
	t->base.ranges = ranges;
	t->base.mix_law = SS_XG_MIX_EQUAL_POWER;
	t->base.render = drive_render;
	t->base.clear = drive_clear;
	t->base.destroy = drive_destroy;
	ss_xg_drive_section_init(&t->section, sr);
	gate_init(&t->gate, sr);
	t->gated = (block == SS_XG_BLOCK_INSERTION);
	t->output = 0;
}

/* ── DISTORTION / OVER DRIVE ─────────────────────────────────────────────── */

static const SS_XGParamRange DISTORTION_RANGES[] = {
	{1, 4, 40}, {2, 52, 76}, {3, 34, 60}, {6, 14, 54}, {7, 52, 76}, {8, 10, 120}, {9, 1, 127}, {-1, 0, 0}
};
static void distortion_update(SS_XGEffect *e) {
	DriveEffect *t = (DriveEffect *)e;
	const int16_t *p = e->parameters;
	drive_update_drive(t, p[0], p[4], p[10], p[3], &SS_XG_DISTORTION_VOICING);
	ss_dsp_fo_low_shelf_plateau(&t->section.shelf, ss_xg_eq_frequency(p[1]), ss_xg_eq_gain(p[2]));
	ss_dsp_svf_peaking(&t->section.mid, ss_xg_eq_frequency(p[6]), ss_xg_eq_q(p[8]), ss_xg_eq_gain(p[7]));
}
static void overdrive_update(SS_XGEffect *e) {
	DriveEffect *t = (DriveEffect *)e;
	const int16_t *p = e->parameters;
	drive_update_drive(t, p[0], p[4], p[10], p[3], &OVERDRIVE_VOICING);
	ss_dsp_fo_low_shelf_plateau(&t->section.shelf, ss_xg_eq_frequency(p[1]), ss_xg_eq_gain(p[2]));
	ss_dsp_svf_peaking(&t->section.mid, ss_xg_eq_frequency(p[6]), ss_xg_eq_q(p[8]), ss_xg_eq_gain(p[7]));
}
static const int16_t DISTORTION_DEFAULTS[16] = { 40, 20, 72, 53, 48, 0, 43, 74, 10, 127, 120, 0, 0, 0, 0, 0 };
static const int16_t OVERDRIVE_DEFAULTS[16] = { 29, 24, 68, 45, 55, 0, 41, 72, 10, 127, 104, 0, 0, 0, 0, 0 };

SS_XGEffect *ss_xg_distortion_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock block) {
	DriveEffect *t = (DriveEffect *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	drive_base_init(t, sr, m, block, 0x4900, DISTORTION_DEFAULTS, DISTORTION_RANGES);
	t->base.update = distortion_update;
	ss_xg_effect_reset(&t->base);
	return &t->base;
}
SS_XGEffect *ss_xg_overdrive_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock block) {
	DriveEffect *t = (DriveEffect *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	drive_base_init(t, sr, m, block, 0x4A00, OVERDRIVE_DEFAULTS, DISTORTION_RANGES);
	t->base.update = overdrive_update;
	ss_xg_effect_reset(&t->base);
	return &t->base;
}

/* ── AMP SIMULATOR ───────────────────────────────────────────────────────── */

static void cab_off(SS_DSPFirstOrder *shelf, SS_DSPSVF *mid) {
	ss_dsp_fo_off(shelf); ss_dsp_svf_off(mid);
}
static void cab_stack(SS_DSPFirstOrder *shelf, SS_DSPSVF *mid) {
	ss_dsp_fo_low_shelf_plateau(shelf, 355, 12);
	const double w = ss_dsp_svf_prewarp(mid, 1600);
	const double g = pow(10.0, 6.0 / 20);
	ss_dsp_svf_analog(mid, g * g, 2 * g * w, w * w, 1, 2 * w, w * w);
}
static void cab_combo(SS_DSPFirstOrder *shelf, SS_DSPSVF *mid) {
	ss_dsp_fo_low_shelf_plateau(shelf, 400, 5);
	ss_dsp_svf_peaking(mid, 1000, 1.9, -6);
}
static void cab_tube(SS_DSPFirstOrder *shelf, SS_DSPSVF *mid) {
	ss_dsp_fo_low_shelf_plateau(shelf, 110, 12);
	ss_dsp_svf_peaking(mid, 2800, 2, 12);
}
typedef struct {
	SS_XGDriveVoicing voicing;
	void (*cabinet)(SS_DSPFirstOrder *, SS_DSPSVF *);
} AmpType;
static const AmpType AMP_TYPES[4] = {
	{ {0, 0, 0.7, 1}, cab_off },
	/* MSVC rejects pow() in a static initializer (C2099); -8 dB precomputed. */
	{ {355, 5000, 1.5, 0.39810717055349726}, cab_stack },
	{ {280, 7000, 1.5, 1}, cab_combo },
	{ {400, 2200, 0.7, 1}, cab_tube },
};
static const int16_t AMP_DEFAULTS[16] = { 39, 1, 48, 55, 0, 0, 0, 0, 0, 127, 112, 0, 0, 0, 0, 0 };
static const SS_XGParamRange AMP_RANGES[] = { {1, 0, 3}, {2, 34, 60}, {9, 1, 127}, {-1, 0, 0} };

static void amp_update(SS_XGEffect *e) {
	DriveEffect *t = (DriveEffect *)e;
	const int16_t *p = e->parameters;
	const AmpType *amp = &AMP_TYPES[p[1]];
	/* An amp type change keeps the filter states (the MU2000 steps without a mute). */
	drive_update_drive(t, p[0], p[3], p[10], p[2], &amp->voicing);
	amp->cabinet(&t->section.shelf, &t->section.mid);
}
SS_XGEffect *ss_xg_amp_simulator_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock block) {
	DriveEffect *t = (DriveEffect *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	drive_base_init(t, sr, m, block, 0x4B00, AMP_DEFAULTS, AMP_RANGES);
	t->base.update = amp_update;
	ss_xg_effect_reset(&t->base);
	return &t->base;
}
