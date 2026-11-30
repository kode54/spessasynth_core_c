/*
 * xg_tremolo.c
 * The S-YXG50 tremolo program shared by TREMOLO and AUTO PAN. Port of upstream
 * dsp/tremolo/{xg_tremolo,tremolo,auto_pan}.ts. A triangle LFO, offset, clipped
 * and smoothed (rate-dependent one-pole) shapes the waveform, then drives an
 * amplitude modulation and a modulated delay tap (pitch modulation) per side.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "xg_variation_program.h"
#include "xg_dsp_tables.h"
#include "xg_var0_presets.h"

#if __has_include(<spessasynth_core/xg_effect.h>)
#include <spessasynth_core/xg_effect.h>
#else
#include "spessasynth/synthesizer/dsp/xg_effect.h"
#endif

static const uint8_t LIST_SHAPE_LEFT[] = { 0x72, 0x71, 0x6f, 0x73 };
static const uint8_t LIST_SHAPE_RIGHT[] = { 0x7c, 0x7b, 0x7a, 0x7d };

typedef struct {
	SS_XGEffectProcessor proc; /* must be first */
	SS_XGDSPProgram base;
	int kind; /* 0 tremolo, 1 auto pan */
	const XGVar0PresetDef *preset;
	double smooth_left, smooth_right;
	int lfo_counter;
	int int_left, int_right;
	double frac_left, frac_right;
	double amp_left, amp_right;
} XGTremolo;

#define TREM_FROM_PROG(p) ((XGTremolo *)((char *)(p) - offsetof(XGTremolo, base)))

static double clip1(double v) { return v > 1 ? 1 : (v < -1 ? -1 : v); }

static void trem_render(SS_XGDSPProgram *p, float *output_left, float *output_right,
                        int sample_count, double output_gain) {
	XGTremolo *t = TREM_FROM_PROG(p);
	float *memory = p->memory;
	const size_t mask = p->mask;
	const float *c = p->coefficients;
	const int32_t *tt = p->taps;
	const int32_t tReadL = tt[0x28], tReadR = tt[0x2d], tWriteL = tt[0x3a], tWriteR = tt[0x3b];
	const double rightToL = c[0xaa], rightToR = c[0xad];
	const double outL = c[0xb4] * output_gain, outR = c[0xb9] * output_gain;
	const int step = p->lfo_step, offset1 = p->lfo_offset1, offset2 = p->lfo_offset2;
	const float *inL = p->var_input_left;
	const float *inR = p->var_input_right;
	int pointer = p->pointer;
	uint32_t phase = p->lfo_phase;
	int lfo_counter = t->lfo_counter;
	double smoothLeft = t->smooth_left, smoothRight = t->smooth_right;
	int intLeft = t->int_left, intRight = t->int_right;
	double fracLeft = t->frac_left, fracRight = t->frac_right;
	double ampLeft = t->amp_left, ampRight = t->amp_right;
	for(int i = 0; i < sample_count; i++) {
		if((lfo_counter++ & 3) == 0) {
			phase = (phase + (uint32_t)step) & XG_PHASE_MASK;
			const double shapeL = clip1(xg_chop32(
				(double)xg_triangle((phase - (uint32_t)offset1) & XG_PHASE_MASK) * XG_TRIANGLE_SCALE - c[0x6f]));
			const double shapeR = clip1(xg_chop32(
				(double)xg_triangle((phase - (uint32_t)offset2) & XG_PHASE_MASK) * XG_TRIANGLE_SCALE - c[0x7a]));
			smoothLeft = xg_chop32(xg_chop32(shapeL * c[0x72]) + xg_chop32(c[0x71] * smoothLeft));
			smoothRight = xg_chop32(xg_chop32(shapeR * c[0x7c]) + xg_chop32(c[0x7b] * smoothRight));
			const double x = clip1(xg_chop32(xg_chop32(smoothLeft - c[0x73]) * 4));
			const double y = clip1(xg_chop32(xg_chop32(smoothRight - c[0x7d]) * 4));
			const double vL = xg_chop32(xg_chop32(x * c[0x75]) - xg_chop32(c[0x76] * c[0x74]));
			const double vR = xg_chop32(xg_chop32(y * c[0x85]) - xg_chop32(c[0x86] * c[0x84]));
			intLeft = (int)trunc(vL);
			intRight = (int)trunc(vR);
			fracLeft = xg_chop32(vL - intLeft);
			fracRight = xg_chop32(vR - intRight);
			ampLeft = xg_chop32(xg_chop32(x * c[0x83]) + 1);
			ampRight = xg_chop32(xg_chop32(y * c[0x94]) + 1);
		}
		size_t k = (size_t)(tReadL + pointer + intLeft) & mask;
		const double tapL = ((double)memory[(k + 1) & mask] - memory[k]) * fracLeft + memory[k];
		k = (size_t)(tReadR + pointer + intRight) & mask;
		const double tapR = ((double)memory[(k + 1) & mask] - memory[k]) * fracRight + memory[k];
		const double r = inR[i];
		memory[(tWriteR + pointer) & mask] = (float)(rightToR * r);
		memory[(tWriteL + pointer) & mask] = (float)(rightToL * r + inL[i]);
		output_left[i] = (float)(tapL * ampLeft * outL);
		output_right[i] = (float)(tapR * ampRight * outR);
		pointer = (pointer - 1) & (int)mask;
	}
	p->pointer = pointer;
	p->lfo_phase = phase;
	t->lfo_counter = lfo_counter & 3;
	t->smooth_left = smoothLeft; t->smooth_right = smoothRight;
	t->int_left = intLeft; t->frac_left = fracLeft;
	t->int_right = intRight; t->frac_right = fracRight;
	t->amp_left = ampLeft; t->amp_right = ampRight;
}

static void trem_reset_state(SS_XGDSPProgram *p) {
	XGTremolo *t = TREM_FROM_PROG(p);
	t->smooth_left = t->smooth_right = 0;
	t->lfo_counter = 0;
	t->int_left = t->int_right = 0;
	t->frac_left = t->frac_right = 0;
	t->amp_left = t->amp_right = 1;
	memset(p->var_eq_state, 0, sizeof(p->var_eq_state));
	p->lfo_phase = 0;
}

static void trem_shape_lfo(SS_XGDSPProgram *p, const uint8_t *list) {
	uint16_t *w = p->coefficient_words;
	const int rate = w[0x77];
	w[list[1]] = w[list[0]] = (uint16_t)rate;
	w[list[2]] = (uint16_t)(((rate << 16) >> 20 < 10 ? (rate << 16) >> 20 : 10) + 0xf5);
	w[list[3]] = 0x3c0;
	xg_push_coefficients(p, list, 4, 0);
}

static uint16_t trem_output_word(XGTremolo *t, int level) {
	return (uint16_t)((t->preset->variation_gain * level) >> 6);
}

static void trem_convert(SS_XGDSPProgram *p, int param) {
	XGTremolo *t = TREM_FROM_PROG(p);
	const int16_t *pp = p->params;
	uint16_t *w = p->coefficient_words;
	if(t->kind == 0) { /* TREMOLO */
		static const uint8_t LIST_INPUT_COEFFICIENT[] = { 0xaa, 0xb4, 0xb9 };
		static const uint8_t LIST_INPUT_ADDRESS[] = { 0x3b, 0x2d, 0x2e };
		switch(param) {
			case 0:
				xg_var_lfo_rate(p, pp[0]);
				trem_shape_lfo(p, LIST_SHAPE_LEFT);
				trem_shape_lfo(p, LIST_SHAPE_RIGHT);
				break;
			case 1: {
				w[0x83] = w[0x94] = xg_var_amplitude_depth(pp[1]);
				const uint8_t l[] = { 0x83, 0x94 };
				xg_push_coefficients(p, l, 2, 0);
				break;
			}
			case 2: {
				w[0x75] = w[0x85] = xg_var_pitch_depth(pp[2] >> 2);
				const uint8_t l[] = { 0x75, 0x85 };
				xg_push_coefficients(p, l, 2, 0);
				break;
			}
			case 5: case 6:
				xg_var_design_low_eq(p, pp[5], pp[6], !p->insertion || pp[14] != 0);
				break;
			case 7: case 8:
				xg_var_design_high_eq(p, pp[7], pp[8]);
				break;
			case 13: {
				w[0x79] = xg_phase_word(pp[13]);
				const uint8_t l[] = { 0x79 };
				xg_push_coefficients(p, l, 1, 0);
				break;
			}
			case 14: {
				uint16_t *a = p->address_words;
				if(pp[14] == 0) {
					w[0xaa] = 0x200;
					w[0xb9] = w[0xb4] = trem_output_word(t, p->insertion ? 0x16a : 0x200);
					a[0x3b] = 0;
					a[0x2d] = (uint16_t)(xg_signed_address(p, 0x3a) + 1);
					a[0x2e] = (uint16_t)(xg_signed_address(p, 0x3a) + 2);
				} else {
					w[0xaa] = 0;
					w[0xb9] = w[0xb4] = trem_output_word(t, 0x200);
					a[0x3b] = 0x400;
					a[0x2d] = 0x401;
					a[0x2e] = 0x402;
				}
				xg_push_coefficients(p, LIST_INPUT_COEFFICIENT, 3, 0);
				xg_push_addresses(p, LIST_INPUT_ADDRESS, 3, 0);
				trem_convert(p, 5);
				trem_convert(p, 7);
				break;
			}
			default: break;
		}
	} else { /* AUTO PAN */
		static const uint8_t LIST_OUTPUT[] = { 0xb4, 0xb9 };
		static const int DIRECTION_PHASES[5][2] = {
			{ 0x40, 0x7c }, { 0x54, 0x40 }, { 0x40, 0x54 }, { 0x5e, 0x40 }, { 0x40, 0x5e }
		};
		switch(param) {
			case 0:
				xg_var_lfo_rate(p, pp[0]);
				if(pp[3] <= 4) {
					trem_shape_lfo(p, LIST_SHAPE_LEFT);
					trem_shape_lfo(p, LIST_SHAPE_RIGHT);
				}
				break;
			case 1: {
				w[0x83] = w[0x94] = xg_var_amplitude_depth(pp[3] < 5 ? pp[1] : -pp[1]);
				const uint8_t l[] = { 0x83, 0x94 };
				xg_push_coefficients(p, l, 2, 0);
				break;
			}
			case 2: {
				w[0x75] = w[0x85] = xg_var_pitch_depth((pp[3] == 3 || pp[3] == 4) ? pp[2] >> 2 : 0);
				const uint8_t l[] = { 0x75, 0x85 };
				xg_push_coefficients(p, l, 2, 0);
				break;
			}
			case 3: {
				if(pp[3] > 4) {
					w[0x6e] = xg_phase_word(0x40);
					w[0x79] = xg_phase_word(0x7c);
					w[0x71] = w[0x72] = w[0x7b] = w[0x7c] = 0x3ff;
					w[0x6f] = w[0x7a] = 0x340;
					w[0x73] = w[0x7d] = 0x200;
					const uint8_t lp[] = { 0x6e, 0x79 };
					xg_push_coefficients(p, lp, 2, 0);
					xg_push_coefficients(p, LIST_SHAPE_LEFT, 4, 0);
					xg_push_coefficients(p, LIST_SHAPE_RIGHT, 4, 0);
				} else {
					w[0x6e] = xg_phase_word(DIRECTION_PHASES[pp[3]][0]);
					w[0x79] = xg_phase_word(DIRECTION_PHASES[pp[3]][1]);
					const uint8_t lp[] = { 0x6e, 0x79 };
					xg_push_coefficients(p, lp, 2, 0);
					trem_shape_lfo(p, LIST_SHAPE_LEFT);
					trem_shape_lfo(p, LIST_SHAPE_RIGHT);
				}
				trem_convert(p, 1);
				trem_convert(p, 2);
				break;
			}
			case 5: case 6:
				xg_var_design_low_eq(p, pp[5], pp[6], false);
				break;
			case 7: case 8:
				xg_var_design_high_eq(p, pp[7], pp[8]);
				break;
			case 9:
				w[0xb9] = w[0xb4] = trem_output_word(t, p->insertion ? 0x16a : 0x2d4);
				xg_push_coefficients(p, LIST_OUTPUT, 2, 0);
				break;
			default: break;
		}
	}
}

static const uint8_t INIT_ORDER_TREM[] = { 0, 1, 2, 13, 14 };
static const uint8_t INIT_ORDER_PAN[] = { 0, 3, 5, 7 };
static const uint8_t CONN_TREM[] = { 14 };
static const uint8_t CONN_PAN[] = { 9 };

static SS_XGEffectProcessor *trem_create(const XGVar0PresetDef *preset, int kind,
                                         double sr, int max_buf, float *memory, bool variation) {
	(void)variation;
	XGTremolo *t = (XGTremolo *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	size_t length = (size_t)ceil((XG_VAR_MEMORY_SIZE * sr) / XG_DSP_SAMPLE_RATE);
	size_t pow2 = 1;
	while(pow2 < length) pow2 <<= 1;
	xg_program_init(&t->base, sr, max_buf, memory, pow2, 0);
	t->kind = kind;
	t->preset = preset;
	t->base.var_input_left = (float *)calloc(max_buf, sizeof(float));
	t->base.var_input_right = (float *)calloc(max_buf, sizeof(float));
	t->base.type = preset->type;
	t->base.words = preset->words;
	t->base.defaults = preset->defaults;
	t->base.coefficient_list = XG_VAR_COEFFICIENT_LIST;
	t->base.coefficient_list_count = sizeof(XG_VAR_COEFFICIENT_LIST);
	t->base.address_list = XG_VAR_ADDRESS_LIST;
	t->base.address_list_count = sizeof(XG_VAR_ADDRESS_LIST);
	t->base.init_order = kind == 0 ? INIT_ORDER_TREM : INIT_ORDER_PAN;
	t->base.init_order_count = kind == 0 ? sizeof(INIT_ORDER_TREM) : sizeof(INIT_ORDER_PAN);
	t->base.connection_parameters = kind == 0 ? CONN_TREM : CONN_PAN;
	t->base.connection_parameters_count = kind == 0 ? sizeof(CONN_TREM) : sizeof(CONN_PAN);
	t->base.ranges[5][0] = 8; t->base.ranges[5][1] = 40;
	t->base.ranges[6][0] = 52; t->base.ranges[6][1] = 76;
	t->base.ranges[7][0] = 28; t->base.ranges[7][1] = 58;
	t->base.ranges[8][0] = 52; t->base.ranges[8][1] = 76;
	if(kind == 0) {
		t->base.ranges[13][0] = 4; t->base.ranges[13][1] = 124;
		t->base.ranges[14][0] = 0; t->base.ranges[14][1] = 1;
	} else {
		t->base.ranges[3][0] = 0; t->base.ranges[3][1] = 5;
	}
	t->base.convert = trem_convert;
	t->base.process = xg_variation_process;
	t->base.prepare_input = xg_var_stereo_prepare_input;
	t->base.render = trem_render;
	t->base.reset_state = trem_reset_state;
	t->base.push_hook = xg_var_stereo_push_hook;
	return &t->proc;
}

static void trem_proc_reset(SS_XGEffectProcessor *self) { xg_program_reset(&((XGTremolo *)self)->base); }
static void trem_proc_set(SS_XGEffectProcessor *self, int param, int value) {
	xg_program_set_parameter(&((XGTremolo *)self)->base, param, value);
}
static void trem_proc_process(SS_XGEffectProcessor *self, const float *iL, const float *iR,
                              float *oL, float *oR, int n, bool ins) {
	SS_XGDSPProgram *p = &((XGTremolo *)self)->base;
	p->process(p, iL, iR, oL, oR, n, ins);
}
static void trem_proc_free(SS_XGEffectProcessor *self) {
	XGTremolo *t = (XGTremolo *)self;
	free(t->base.var_input_left);
	free(t->base.var_input_right);
	free(t);
}

#define TREM_CREATE_FN(name, idx, kind) \
	SS_XGEffectProcessor *name(double sr, int mb, float *mem, bool var) { \
		SS_XGEffectProcessor *p = trem_create(&XG_VAR0_PRESETS[idx], kind, sr, mb, mem, var); \
		if(p) { p->reset = trem_proc_reset; p->set_parameter = trem_proc_set; \
		        p->process = trem_proc_process; p->free = trem_proc_free; \
		        xg_program_reset(&((XGTremolo *)p)->base); } \
		return p; \
	}
TREM_CREATE_FN(ss_xg_tremolo_create, 0, 0)
TREM_CREATE_FN(ss_xg_auto_pan_create, 1, 1)