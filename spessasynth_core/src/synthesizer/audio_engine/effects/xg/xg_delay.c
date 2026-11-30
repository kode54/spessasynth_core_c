/*
 * xg_delay.c
 * The S-YXG50 variation delay program shared by DELAY L,C,R / DELAY L,R /
 * ECHO / CROSS DELAY. Port of upstream dsp/delay/{xg_delay,delay_lcr,delay_lr,
 * echo,cross_delay}.ts. Two delay lines with two damped feedback taps (A, B)
 * and two output taps (C, D); a coefficient matrix routes inputs/feedback into
 * the lines and taps into the outputs, each type sets its own routing.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "xg_variation_program.h"
#include "xg_dsp_tables.h"
#include "xg_delay_tables.h"
#include "xg_delay_presets.h"

#if __has_include(<spessasynth_core/xg_effect.h>)
#include <spessasynth_core/xg_effect.h>
#else
#include "spessasynth/synthesizer/dsp/xg_effect.h"
#endif

#define LEFT_BASE 0x3a
#define RIGHT_BASE 0x3b
#define RIGHT_LINE_START 16384

static const uint8_t LIST_DAMP_A[] = { 0x9f, 0x9e };
static const uint8_t LIST_DAMP_B[] = { 0xa1, 0xa0 };

typedef struct {
	SS_XGEffectProcessor proc; /* block-facing vtable, must be first */
	SS_XGDSPProgram base;
	int kind; /* 0 LCR, 1 LR, 2 Echo, 3 CrossDelay */
	const XGVariationPresetDef *preset;
	double damp_a, damp_b;
} XGDelay;

#define DELAY_FROM_PROG(p) ((XGDelay *)((char *)(p) - offsetof(XGDelay, base)))

static void delay_place_tap(SS_XGDSPProgram *p, int tap, int time, int base) {
	p->address_words[tap] = (uint16_t)(xg_to_address_100us(time) + xg_signed_address(p, base));
	const uint8_t l[] = { (uint8_t)tap };
	xg_push_addresses(p, l, 1, 0);
}

/* ── Render ──────────────────────────────────────────────────────────────── */

static void delay_render(SS_XGDSPProgram *p, float *output_left, float *output_right,
                         int sample_count, double output_gain) {
	XGDelay *d = DELAY_FROM_PROG(p);
	float *memory = p->memory;
	const size_t mask = p->mask;
	const float *c = p->coefficients;
	const int32_t *t = p->taps;
	const int32_t tA = t[0x28], tB = t[0x2d], tC = t[0x33], tD = t[0x38];
	const int32_t tWriteA = t[0x3a], tWriteB = t[0x3b];
	const double dampInA = c[0x9f], dampFbA = c[0x9e], dampInB = c[0xa1], dampFbB = c[0xa0];
	const double rightToA = c[0xaa], aToA = c[0xab], bToA = c[0xac];
	const double rightToB = c[0xad], aToB = c[0xae], bToB = c[0xaf];
	const double leftToL = c[0xb2] * output_gain, rightToL = c[0xb3] * output_gain;
	const double aToL = c[0xb4] * output_gain, cToL = c[0xb5] * output_gain, dToL = c[0xb6] * output_gain;
	const double leftToR = c[0xb7] * output_gain, rightToR = c[0xb8] * output_gain;
	const double bToR = c[0xb9] * output_gain, cToR = c[0xba] * output_gain, dToR = c[0xbb] * output_gain;
	const float *inL = p->var_input_left;
	const float *inR = p->var_input_right;
	int pointer = p->pointer;
	double dampA = d->damp_a, dampB = d->damp_b;
	for(int i = 0; i < sample_count; i++) {
		const double a = memory[(tA + pointer) & mask];
		const double b = memory[(tB + pointer) & mask];
		const double tapC = memory[(tC + pointer) & mask];
		const double tapD = memory[(tD + pointer) & mask];
		const double dampedA = a * dampInA + dampFbA * dampA;
		dampA = a;
		const double dampedB = b * dampInB + dampFbB * dampB;
		dampB = b;
		const double l = inL[i];
		const double r = inR[i];
		/* The right line is written first so the left line wins a shared address. */
		memory[(tWriteB + pointer) & mask] = (float)(rightToB * r + dampedA * aToB + dampedB * bToB);
		memory[(tWriteA + pointer) & mask] = (float)(rightToA * r + dampedA * aToA + dampedB * bToA + l);
		output_left[i] = (float)(rightToL * r + a * aToL + tapC * cToL + tapD * dToL + leftToL * l);
		output_right[i] = (float)(leftToR * l + b * bToR + tapC * cToR + tapD * dToR + rightToR * r);
		pointer = (pointer - 1) & (int)mask;
	}
	p->pointer = pointer;
	d->damp_a = dampA;
	d->damp_b = dampB;
}

static void delay_reset_state(SS_XGDSPProgram *p) {
	XGDelay *d = DELAY_FROM_PROG(p);
	d->damp_a = d->damp_b = 0;
	memset(p->var_eq_state, 0, sizeof(p->var_eq_state));
	p->lfo_phase = 0;
}

/* ── Converters ──────────────────────────────────────────────────────────── */

static void delay_convert(SS_XGDSPProgram *p, int param) {
	XGDelay *d = DELAY_FROM_PROG(p);
	const int16_t *pp = p->params;
	uint16_t *w = p->coefficient_words;
	switch(d->kind) {
		case 0: { /* DELAY L,C,R */
			static const uint8_t LIST_MIX[] = { 0xb2, 0xb5, 0xb8, 0xb9, 0xbb, 0xb6 };
			switch(param) {
				case 0: delay_place_tap(p, 0x33, pp[0], LEFT_BASE); break;
				case 1: delay_place_tap(p, 0x2d, pp[1], LEFT_BASE); break;
				case 2: delay_place_tap(p, 0x38, pp[2], LEFT_BASE); break;
				case 3: delay_place_tap(p, 0x28, pp[3], LEFT_BASE); break;
				case 4: {
					w[0xab] = xg_feedback_word(pp[4]);
					const uint8_t l[] = { 0xab };
					xg_push_coefficients(p, l, 1, 0);
					break;
				}
				case 5: case 9: {
					const int mix = xg_mix_index(p);
					w[0xb8] = w[0xb2] = (uint16_t)(XG_MIX_DRY[mix] & 0x3ff);
					int wet = XG_MIX_WET[mix];
					if(p->insertion) wet >>= 1;
					w[0xb9] = w[0xb5] = (uint16_t)(wet & 0x3ff);
					w[0xbb] = w[0xb6] = (uint16_t)((int)trunc(wet * XG_DELAY_LEVEL[pp[5]]) & 0x3ff);
					xg_push_coefficients(p, LIST_MIX, 6, 0);
					break;
				}
				case 6: xg_var_design_damping(p, pp[6], LIST_DAMP_A); break;
				case 12: case 13: xg_var_design_low_eq(p, pp[12], pp[13], false); break;
				case 14: case 15: xg_var_design_high_eq(p, pp[14], pp[15]); break;
				default: break;
			}
			break;
		}
		case 1: { /* DELAY L,R */
			static const uint8_t LIST_MIX[] = { 0xb2, 0xb5, 0xb8, 0xbb };
			switch(param) {
				case 0: delay_place_tap(p, 0x33, pp[0], LEFT_BASE); break;
				case 1: delay_place_tap(p, 0x38, pp[1], LEFT_BASE); break;
				case 2: delay_place_tap(p, 0x28, pp[2], LEFT_BASE); break;
				case 3: delay_place_tap(p, 0x2d, pp[3], LEFT_BASE); break;
				case 4: {
					w[0xac] = w[0xab] = (uint16_t)((((pp[4] - 0x40) * 0x7d) >> 5) & 0x3ff);
					const uint8_t l[] = { 0xab, 0xac };
					xg_push_coefficients(p, l, 2, 0);
					break;
				}
				case 5:
					xg_var_design_damping(p, pp[5], LIST_DAMP_A);
					xg_var_design_damping(p, pp[5], LIST_DAMP_B);
					break;
				case 9: {
					const int mix = xg_mix_index(p);
					w[0xb8] = w[0xb2] = (uint16_t)(XG_MIX_DRY[mix] & 0x3ff);
					int wet = XG_MIX_WET[mix];
					if(p->insertion) wet >>= 1;
					w[0xbb] = w[0xb5] = (uint16_t)(wet & 0x3ff);
					xg_push_coefficients(p, LIST_MIX, 4, 0);
					break;
				}
				case 12: case 13: xg_var_design_low_eq(p, pp[12], pp[13], false); break;
				case 14: case 15: xg_var_design_high_eq(p, pp[14], pp[15]); break;
				default: break;
			}
			break;
		}
		case 2: { /* ECHO */
			static const uint8_t LIST_MIX[] = { 0xb2, 0xb4, 0xb5, 0xb8, 0xb9, 0xbb };
			switch(param) {
				case 0: delay_place_tap(p, 0x28, pp[0], LEFT_BASE); break;
				case 1: {
					w[0xab] = xg_feedback_word(pp[1]);
					const uint8_t l[] = { 0xab };
					xg_push_coefficients(p, l, 1, 0);
					break;
				}
				case 2: delay_place_tap(p, 0x2d, pp[2], RIGHT_BASE); break;
				case 3: {
					w[0xaf] = xg_feedback_word(pp[3]);
					const uint8_t l[] = { 0xaf };
					xg_push_coefficients(p, l, 1, 0);
					break;
				}
				case 4:
					xg_var_design_damping(p, pp[4], LIST_DAMP_A);
					xg_var_design_damping(p, pp[4], LIST_DAMP_B);
					break;
				case 5: delay_place_tap(p, 0x33, pp[5], LEFT_BASE); break;
				case 6: delay_place_tap(p, 0x38, pp[6], RIGHT_BASE); break;
				case 7: case 9: {
					const int mix = xg_mix_index(p);
					w[0xb8] = w[0xb2] = (uint16_t)(XG_MIX_DRY[mix] & 0x3ff);
					const int wet = XG_MIX_WET[mix];
					w[0xb9] = w[0xb4] = (uint16_t)(wet & 0x3ff);
					w[0xbb] = w[0xb5] = (uint16_t)((int)trunc(wet * XG_DELAY_LEVEL[pp[7]]) & 0x3ff);
					xg_push_coefficients(p, LIST_MIX, 6, 0);
					break;
				}
				case 12: case 13: xg_var_design_low_eq(p, pp[12], pp[13], false); break;
				case 14: case 15: xg_var_design_high_eq(p, pp[14], pp[15]); break;
				default: break;
			}
			break;
		}
		case 3: { /* CROSS DELAY */
			static const uint8_t LIST_MIX[] = { 0xb2, 0xb4, 0xb8, 0xb9 };
			const bool swapped = pp[3] == 1;
			switch(param) {
				case 0: delay_place_tap(p, 0x2d, pp[0], swapped ? RIGHT_BASE : LEFT_BASE); break;
				case 1: delay_place_tap(p, 0x28, pp[1], swapped ? LEFT_BASE : RIGHT_BASE); break;
				case 2: {
					const int level = xg_feedback_word(pp[2]);
					w[0xaf] = w[0xab] = (uint16_t)(swapped ? 0 : level);
					w[0xae] = w[0xac] = (uint16_t)(swapped ? level : 0);
					const uint8_t l[] = { 0xab, 0xaf, 0xac, 0xae };
					xg_push_coefficients(p, l, 4, 0);
					break;
				}
				case 3: {
					const bool separate = pp[3] == 2;
					w[0xaa] = (uint16_t)(separate ? 0 : 0x200);
					w[0xad] = (uint16_t)(separate ? 0x200 : 0);
					p->address_words[LEFT_BASE] = (uint16_t)(swapped ? RIGHT_LINE_START : 1);
					p->address_words[RIGHT_BASE] = (uint16_t)(swapped ? 1 : RIGHT_LINE_START);
					const uint8_t lc[] = { 0xaa, 0xad };
					xg_push_coefficients(p, lc, 2, 0);
					const uint8_t la[] = { LEFT_BASE, RIGHT_BASE };
					xg_push_addresses(p, la, 2, 0);
					delay_convert(p, 0);
					delay_convert(p, 1);
					delay_convert(p, 2);
					delay_convert(p, 9);
					break;
				}
				case 4:
					xg_var_design_damping(p, pp[4], LIST_DAMP_A);
					xg_var_design_damping(p, pp[4], LIST_DAMP_B);
					break;
				case 9: {
					const int mix = xg_mix_index(p);
					w[0xb8] = w[0xb2] = (uint16_t)(XG_MIX_DRY[mix] & 0x3ff);
					int wet = XG_MIX_WET[mix];
					if(pp[3] < 2) wet >>= 1;
					w[0xb9] = w[0xb4] = (uint16_t)(wet & 0x3ff);
					xg_push_coefficients(p, LIST_MIX, 4, 0);
					break;
				}
				case 12: case 13: xg_var_design_low_eq(p, pp[12], pp[13], false); break;
				case 14: case 15: xg_var_design_high_eq(p, pp[14], pp[15]); break;
				default: break;
			}
			break;
		}
		default: break;
	}
}

/* ── Creation ────────────────────────────────────────────────────────────── */

static void delay_set_ranges(SS_XGDSPProgram *p, int kind) {
	/* Common EQ ranges. */
	p->ranges[12][0] = 8; p->ranges[12][1] = 40;
	p->ranges[13][0] = 52; p->ranges[13][1] = 76;
	p->ranges[14][0] = 28; p->ranges[14][1] = 58;
	p->ranges[15][0] = 52; p->ranges[15][1] = 76;
	p->ranges[9][0] = 1; p->ranges[9][1] = 127;
	if(kind == 0) { /* LCR */
		for(int i = 0; i < 4; i++) { p->ranges[i][0] = 1; p->ranges[i][1] = 7150; }
		p->ranges[4][0] = 1; p->ranges[4][1] = 127;
		p->ranges[6][0] = 1; p->ranges[6][1] = 10;
	} else if(kind == 1) { /* LR */
		for(int i = 0; i < 4; i++) { p->ranges[i][0] = 1; p->ranges[i][1] = 7150; }
		p->ranges[4][0] = 1; p->ranges[4][1] = 127;
		p->ranges[5][0] = 1; p->ranges[5][1] = 10;
	} else if(kind == 2) { /* Echo */
		p->ranges[0][0] = 1; p->ranges[0][1] = 3550;
		p->ranges[1][0] = 1; p->ranges[1][1] = 127;
		p->ranges[2][0] = 1; p->ranges[2][1] = 3550;
		p->ranges[3][0] = 1; p->ranges[3][1] = 127;
		p->ranges[4][0] = 1; p->ranges[4][1] = 10;
		p->ranges[5][0] = 1; p->ranges[5][1] = 3550;
		p->ranges[6][0] = 1; p->ranges[6][1] = 3550;
	} else { /* CrossDelay */
		p->ranges[0][0] = 1; p->ranges[0][1] = 3550;
		p->ranges[1][0] = 1; p->ranges[1][1] = 3550;
		p->ranges[2][0] = 1; p->ranges[2][1] = 127;
		p->ranges[3][0] = 0; p->ranges[3][1] = 2;
		p->ranges[4][0] = 1; p->ranges[4][1] = 10;
	}
}

static const uint8_t INIT_ORDER_LCR[] = { 0, 1, 2, 3, 4, 5, 6, 12, 14 };
static const uint8_t INIT_ORDER_LR[] = { 0, 1, 2, 3, 4, 5, 9, 12, 14 };
static const uint8_t INIT_ORDER_ECHO[] = { 0, 1, 2, 3, 4, 5, 6, 7, 12, 14 };
static const uint8_t INIT_ORDER_CROSS[] = { 3, 0, 1, 4, 12, 14 };
static const uint8_t CONNECTION_PARAMETERS[] = { 9 };

static SS_XGEffectProcessor *delay_create(const XGVariationPresetDef *preset, int kind,
                                          double sr, int max_buf, float *memory, bool variation) {
	(void)variation;
	XGDelay *d = (XGDelay *)calloc(1, sizeof(*d));
	if(!d) return NULL;
	size_t length = (size_t)ceil((XG_VAR_MEMORY_SIZE * sr) / XG_DSP_SAMPLE_RATE);
	size_t pow2 = 1;
	while(pow2 < length) pow2 <<= 1;
	xg_program_init(&d->base, sr, max_buf, memory, pow2, 0);
	d->kind = kind;
	d->preset = preset;
	d->base.var_input_left = (float *)calloc(max_buf, sizeof(float));
	d->base.var_input_right = (float *)calloc(max_buf, sizeof(float));
	d->base.type = preset->type;
	d->base.words = preset->words;
	d->base.defaults = preset->defaults;
	d->base.coefficient_list = XG_VAR_COEFFICIENT_LIST;
	d->base.coefficient_list_count = sizeof(XG_VAR_COEFFICIENT_LIST);
	d->base.address_list = XG_VAR_ADDRESS_LIST;
	d->base.address_list_count = sizeof(XG_VAR_ADDRESS_LIST);
	d->base.connection_parameters = CONNECTION_PARAMETERS;
	d->base.connection_parameters_count = sizeof(CONNECTION_PARAMETERS);
	switch(kind) {
		case 0: d->base.init_order = INIT_ORDER_LCR; d->base.init_order_count = sizeof(INIT_ORDER_LCR); break;
		case 1: d->base.init_order = INIT_ORDER_LR; d->base.init_order_count = sizeof(INIT_ORDER_LR); break;
		case 2: d->base.init_order = INIT_ORDER_ECHO; d->base.init_order_count = sizeof(INIT_ORDER_ECHO); break;
		default: d->base.init_order = INIT_ORDER_CROSS; d->base.init_order_count = sizeof(INIT_ORDER_CROSS); break;
	}
	delay_set_ranges(&d->base, kind);
	d->base.convert = delay_convert;
	d->base.process = xg_variation_process;
	d->base.prepare_input = xg_var_stereo_prepare_input;
	d->base.render = delay_render;
	d->base.reset_state = delay_reset_state;
	d->base.push_hook = xg_var_stereo_push_hook;
	return &d->proc;
}

static void delay_proc_reset(SS_XGEffectProcessor *self) { xg_program_reset(&((XGDelay *)self)->base); }
static void delay_proc_set(SS_XGEffectProcessor *self, int param, int value) {
	xg_program_set_parameter(&((XGDelay *)self)->base, param, value);
}
static void delay_proc_process(SS_XGEffectProcessor *self, const float *iL, const float *iR,
                               float *oL, float *oR, int n, bool ins) {
	SS_XGDSPProgram *p = &((XGDelay *)self)->base;
	p->process(p, iL, iR, oL, oR, n, ins);
}
static void delay_proc_free(SS_XGEffectProcessor *self) {
	XGDelay *d = (XGDelay *)self;
	free(d->base.var_input_left);
	free(d->base.var_input_right);
	free(d);
}

#define DELAY_CREATE_FN(name, idx, kind) \
	SS_XGEffectProcessor *name(double sr, int mb, float *mem, bool var) { \
		SS_XGEffectProcessor *p = delay_create(&XG_DELAY_PRESETS[idx], kind, sr, mb, mem, var); \
		if(p) { p->reset = delay_proc_reset; p->set_parameter = delay_proc_set; \
		        p->process = delay_proc_process; p->free = delay_proc_free; \
		        xg_program_reset(&((XGDelay *)p)->base); } \
		return p; \
	}
DELAY_CREATE_FN(ss_xg_delay_lcr_create, 0, 0)
DELAY_CREATE_FN(ss_xg_delay_lr_create, 1, 1)
DELAY_CREATE_FN(ss_xg_echo_create, 2, 2)
DELAY_CREATE_FN(ss_xg_cross_delay_create, 3, 3)