/*
 * parallel_combination.c
 * OD1 / OD2, OD / Rotary, OD / Phaser, OD / AutoWah, PH / Rotary and
 * PH / AutoWah (0x1103-0x1108) — the Sound Canvas VA model.  Port of upstream
 * effects/gs/implementation/dsp/effects/{parallel_effect,parallel_combination,
 * parallel_combinations}.ts: a drive, phaser, auto wah or rotary on the left
 * input and another on the right one, each panned (16, 18) and levelled
 * (17, 19) into both outputs, then the output level (20).  Effect 1 takes
 * parameters 1-5 and EFX control source 1, effect 2 parameters 6-15 and
 * source 2, and each stage's target is the parameter its source moves.  There
 * is no mix with the input around the effects (the phaser has its own mix) and
 * no EQ.
 *
 * The stage of a combination reads the left input one 32 kHz sample late, so
 * effect 1 reaches the left output one sample late and the right one two
 * (OutputLag), effect 2 the left output at once and the right one a sample
 * late (lagSecond) — except the rotary, whose right microphone is already a
 * sample late.
 */

#include "../insertion_internal.h"
#include "../conversion.h"
#include "../glue.h"
#include "../blocks/output_lag.h"
#include "parallel_stage.h"

/* A stage and the gains the program puts around it: the programs differ by a
 * 127/128 here and there. */
typedef struct {
	int kind;
	double input, output;
} PC_StageSpec;

/* A parameter's largest value; the list ends at 0xff. */
typedef struct {
	uint8_t index, maximum;
} PC_Limit;

typedef struct {
	SS_InsertionProcessor base;
	const uint8_t *defaults;
	uint8_t parameters[20];
	uint8_t param_max[20];
	int8_t control[2];
	SS_ParallelStage *first, *second;
	SS_EFXOutputLag first_lag_l, first_lag_r, second_lag;
	double first_input, second_input, first_output, second_output;
	/* Effect 1's share of the outputs of this sample, effect 2's pans. */
	double left, right, gain_l, gain_r;
	double first_l, first_r;
} SS_ParallelCombFX;

/* OD1 / OD2 (`11 03`): a drive with the amp simulator on each input. */
static const uint8_t PC_OD12_DEFAULTS[20] = {
	0x00, 0x30, 0x01, 0x01, 0x00, 0x01, 0x4c, 0x03, 0x01, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x60, 0x7f, 0x54, 0x7f
};
static const PC_Limit PC_OD12_LIMITS[] = {
	{ 0, 1 }, { 2, 3 }, { 3, 1 }, { 5, 1 }, { 7, 3 }, { 8, 1 }, { 0xff, 0 }
};
/* OD / Rotary (`11 04`): the drive on the left input, the rotary on the right
 * one. */
static const uint8_t PC_ODR_DEFAULTS[20] = {
	0x00, 0x30, 0x01, 0x01, 0x00, 0x06, 0x71, 0x18, 0x7f, 0x11,
	0x78, 0x58, 0x40, 0x60, 0x00, 0x00, 0x60, 0x7f, 0x7f, 0x7f
};
/* OD / Phaser (`11 05`): the drive on the left input, the phaser on the right
 * one. */
static const uint8_t PC_ODP_DEFAULTS[20] = {
	0x00, 0x30, 0x01, 0x01, 0x00, 0x24, 0x10, 0x40, 0x10, 0x7f,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x60, 0x7f, 0x7f, 0x7f
};
/* OD / AutoWah (`11 06`): the drive on the left input, the auto wah on the
 * right one.  It takes the 127/128 after the filter, unlike PH / AutoWah. */
static const uint8_t PC_ODA_DEFAULTS[20] = {
	0x00, 0x30, 0x01, 0x01, 0x00, 0x01, 0x00, 0x44, 0x3e, 0x28,
	0x48, 0x01, 0x00, 0x00, 0x00, 0x00, 0x60, 0x7f, 0x7f, 0x7f
};
static const PC_Limit PC_ODA_LIMITS[] = {
	{ 0, 1 }, { 2, 3 }, { 3, 1 }, { 5, 1 }, { 11, 1 }, { 0xff, 0 }
};
/* PH / Rotary (`11 07`): the phaser on the left input, the rotary on the right
 * one. */
static const uint8_t PC_PHR_DEFAULTS[20] = {
	0x24, 0x10, 0x40, 0x10, 0x7f, 0x06, 0x71, 0x18, 0x7f, 0x11,
	0x78, 0x58, 0x40, 0x60, 0x00, 0x00, 0x7f, 0x7f, 0x7f, 0x7f
};
/* PH / AutoWah (`11 08`): the phaser on the left input, the auto wah on the
 * right one.  The phaser takes its input (and its dry signal) at 127/128, and
 * so does the wah, as in the Auto Wah. */
static const uint8_t PC_PHA_DEFAULTS[20] = {
	0x24, 0x10, 0x40, 0x10, 0x7f, 0x01, 0x00, 0x44, 0x3e, 0x28,
	0x48, 0x01, 0x00, 0x00, 0x00, 0x00, 0x7f, 0x7f, 0x7f, 0x7f
};
static const PC_Limit PC_PHA_LIMITS[] = { { 5, 1 }, { 11, 1 }, { 0xff, 0 } };
/* The drive's type byte is two-way, its amp type is one of four, its amp
 * switch is two-way. */
static const PC_Limit PC_DRIVE_LIMITS[] = {
	{ 0, 1 }, { 2, 3 }, { 3, 1 }, { 0xff, 0 }
};

#define PC_DRIVE { SS_PARALLEL_DRIVE, 1.0, 1.0 }
#define PC_PHASER { SS_PARALLEL_PHASER, 1.0, 1.0 }
#define PC_PHASER_IN { SS_PARALLEL_PHASER, 127.0 / 128.0, 1.0 }
#define PC_ROTARY { SS_PARALLEL_ROTARY, 1.0, 1.0 }
#define PC_WAH { SS_PARALLEL_WAH, 1.0, 1.0 }
#define PC_WAH_IN { SS_PARALLEL_WAH, 127.0 / 128.0, 1.0 }
#define PC_WAH_OUT { SS_PARALLEL_WAH, 1.0, 127.0 / 128.0 }

typedef struct {
	uint32_t type;
	const uint8_t *defaults;
	const PC_Limit *limits;
	PC_StageSpec first, second;
} PC_Entry;

static const PC_Entry PC_TYPES[] = {
	{ 0x1103, PC_OD12_DEFAULTS, PC_OD12_LIMITS, PC_DRIVE, PC_DRIVE },
	{ 0x1104, PC_ODR_DEFAULTS, PC_DRIVE_LIMITS, PC_DRIVE, PC_ROTARY },
	{ 0x1105, PC_ODP_DEFAULTS, PC_DRIVE_LIMITS, PC_DRIVE, PC_PHASER },
	{ 0x1106, PC_ODA_DEFAULTS, PC_ODA_LIMITS, PC_DRIVE, PC_WAH_OUT },
	{ 0x1107, PC_PHR_DEFAULTS, NULL, PC_PHASER_IN, PC_ROTARY },
	{ 0x1108, PC_PHA_DEFAULTS, PC_PHA_LIMITS, PC_PHASER_IN, PC_WAH_IN }
};

static const PC_Entry *pc_entry(uint32_t type) {
	for(size_t i = 0; i < sizeof(PC_TYPES) / sizeof(PC_TYPES[0]); i++) {
		if(PC_TYPES[i].type == type) return &PC_TYPES[i];
	}
	return NULL;
}

static int pc_controlled(const SS_ParallelCombFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

/* The pans and levels (16-19) with each effect's gain after its level. */
static void pc_update_pans(SS_ParallelCombFX *e, double first, double second) {
	const uint8_t *p = e->parameters;
	e->first_l = ss_efx_pan_left(p[15]) * ss_efx_level_gain(p[16]) * first;
	e->first_r = ss_efx_pan_right(p[15]) * ss_efx_level_gain(p[16]) * first;
	e->gain_l = ss_efx_pan_left(p[17]) * ss_efx_level_gain(p[18]) * second;
	e->gain_r = ss_efx_pan_right(p[17]) * ss_efx_level_gain(p[18]) * second;
}

static void pc_update(SS_ParallelCombFX *e) {
	const uint8_t *p = e->parameters;
	SS_ParallelStage *first = e->first, *second = e->second;
	first->update(first, p, 0, pc_controlled(e, 0, first->target));
	second->update(second, p, 5, pc_controlled(e, 1, 5 + second->target));
	const double level = ss_efx_level_gain(p[19]);
	pc_update_pans(e, level * e->first_output, level * e->second_output);
}

static void pc_clear(SS_ParallelCombFX *e) {
	ss_efx_lag_clear(&e->first_lag_l);
	ss_efx_lag_clear(&e->first_lag_r);
	ss_efx_lag_clear(&e->second_lag);
	e->first->clear(e->first);
	e->second->clear(e->second);
}

static void pc_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_ParallelCombFX *e = (SS_ParallelCombFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	const double gain_l = e->gain_l, gain_r = e->gain_r;
	SS_ParallelStage *first = e->first, *second = e->second;
	for(int i = 0; i < n; i++) {
		first->process(first, iL[i] * e->first_input);
		const double y = first->left;
		e->left = e->first_l * ss_efx_lag_process(&e->first_lag_l, y);
		e->right = e->first_r * ss_efx_lag_process(&e->first_lag_r, y);
		second->process(second, iR[i] * e->second_input);
		const double sr = second->lagged ? second->right
			: ss_efx_lag_process(&e->second_lag, second->right);
		const double ol = e->left + gain_l * second->left;
		const double or = e->right + gain_r * sr;
		oL[start + i] = (float)((double)oL[start + i] + ol);
		oR[start + i] = (float)((double)oR[start + i] + or);
		const double mono = (ol + or) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void pc_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_ParallelCombFX *e = (SS_ParallelCombFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v > e->param_max[idx]) return;
	e->parameters[idx] = (uint8_t)v;
	pc_update(e);
}

static void pc_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_ParallelCombFX *e = (SS_ParallelCombFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	pc_update(e);
}

static void pc_reset(SS_InsertionProcessor *self) {
	SS_ParallelCombFX *e = (SS_ParallelCombFX *)self;
	memcpy(e->parameters, e->defaults, sizeof(e->parameters));
	pc_clear(e);
	pc_update(e);
	/* A type select leaves the rotary's rotors straight at their targets. */
	e->first->settle(e->first);
	e->second->settle(e->second);
}

static void pc_free(SS_InsertionProcessor *self) {
	SS_ParallelCombFX *e = (SS_ParallelCombFX *)self;
	ss_parallel_stage_free(e->first);
	ss_parallel_stage_free(e->second);
	ss_efx_lag_free(&e->first_lag_l);
	ss_efx_lag_free(&e->first_lag_r);
	ss_efx_lag_free(&e->second_lag);
	free(e);
}

SS_InsertionProcessor *ss_insertion_parallel_combination_create(uint32_t type,
	uint32_t sample_rate, uint32_t max_buf_size) {
	(void)max_buf_size;
	const PC_Entry *entry = pc_entry(type);
	if(!entry) return NULL;
	SS_ParallelCombFX *e = (SS_ParallelCombFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = pc_process;
	e->base.set_parameter = pc_set_param;
	e->base.set_control = pc_set_control;
	e->base.reset = pc_reset;
	e->base.free = pc_free;
	e->defaults = entry->defaults;
	memset(e->param_max, 0x7f, sizeof(e->param_max));
	if(entry->limits) {
		for(const PC_Limit *l = entry->limits; l->index != 0xff; l++) {
			e->param_max[l->index] = l->maximum;
		}
	}
	const double sr = (double)sample_rate;
	e->first = ss_parallel_stage_create(entry->first.kind, sr);
	e->second = ss_parallel_stage_create(entry->second.kind, sr);
	if(!e->first || !e->second) {
		pc_free(&e->base);
		return NULL;
	}
	/* The effects take the input at the 127/256 of the shared input stage,
	 * on top of any 127/128 the program puts around them. */
	e->first_input = entry->first.input * SS_EFX_STAGE_INPUT;
	e->second_input = entry->second.input * SS_EFX_STAGE_INPUT;
	e->first_output = entry->first.output * SS_EFX_STAGE_OUTPUT;
	e->second_output = entry->second.output * SS_EFX_STAGE_OUTPUT;
	ss_efx_lag_init(&e->first_lag_l, sr, 1);
	ss_efx_lag_init(&e->first_lag_r, sr, 2);
	ss_efx_lag_init(&e->second_lag, sr, 1);
	pc_reset(&e->base);
	return &e->base;
}
