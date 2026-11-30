/*
 * xg_mono_effects.c
 * Category-2 mono variation programs: 3-BAND EQ and the early reflection
 * family (EARLY REF 1/2, GATE REVERB, REVERSE GATE). Port of upstream
 * dsp/equalizer/three_band_eq.ts and dsp/early_reflections/*.ts. They process
 * a mono sum of the input through the shared mono base input/output sections.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "xg_variation_program.h"
#include "xg_dsp_tables.h"
#include "xg_er_tables.h"
#include "xg_mono_presets.h"

#if __has_include(<spessasynth_core/xg_effect.h>)
#include <spessasynth_core/xg_effect.h>
#else
#include "spessasynth/synthesizer/dsp/xg_effect.h"
#endif

/* ── 3-BAND EQ ───────────────────────────────────────────────────────────── */

typedef struct {
	SS_XGEffectProcessor proc;
	SS_XGDSPProgram base;
	const XGMonoPresetDef *preset;
} XGThreeBandEQ;

static void eq3_render(SS_XGDSPProgram *p, float *oL, float *oR, int n, double output_gain) {
	xg_var_mix_mono(p, n);
	xg_var_filter_output(p, p->var_mono, n);
	xg_var_mix_output(p, p->var_mono, oL, oR, n, output_gain);
}

static void eq3_convert(SS_XGDSPProgram *p, int param) {
	const int16_t *pp = p->params;
	static const uint8_t LIST_LOW_A[] = { 0x70, 0x6f, 0x71 };
	static const uint8_t LIST_LOW_B[] = { 0x73, 0x72, 0x74 };
	static const uint8_t LIST_HIGH_A[] = { 0xa3, 0xa2, 0xa4 };
	static const uint8_t LIST_HIGH_B[] = { 0xab, 0xaa, 0xac };
	static const uint8_t LIST_MID[] = { 0xa9, 0xa8, 0xa7, 0xa6, 0xa5 };
	switch(param) {
		case 0: case 5: {
			const int half = (pp[0] - 0x40) / 2;
			xg_design_first_order(p, XG_FILTER_LOWSHELF, pp[5], half + 0x40, LIST_LOW_A, 0);
			xg_design_first_order(p, XG_FILTER_LOWSHELF, pp[5], pp[0] - half, LIST_LOW_B, 0);
			break;
		}
		case 1: case 2: case 3:
			xg_design_second_order(p, XG_FILTER_PEAKING, pp[1], pp[2], pp[3], LIST_MID);
			break;
		case 4: case 6: {
			const int half = (pp[4] - 0x40) / 2;
			xg_design_first_order(p, XG_FILTER_HIGHSHELF, pp[6], half + 0x40, LIST_HIGH_A, 0);
			xg_design_first_order(p, XG_FILTER_HIGHSHELF, pp[6], pp[4] - half, LIST_HIGH_B, 0);
			break;
		}
		case 16:
			xg_var_mono_input_level(p);
			break;
		default: break;
	}
}

/* ── Early reflections ───────────────────────────────────────────────────── */

typedef struct {
	SS_XGEffectProcessor proc;
	SS_XGDSPProgram base;
	const XGMonoPresetDef *preset;
	double damp_x, damp_y;
} XGEarlyRef;

#define ER_FROM_PROG(p) ((XGEarlyRef *)((char *)(p) - offsetof(XGEarlyRef, base)))

static const uint8_t LIST_REFLECTION_ADDRESS[] = {
	0x3b, 0x32, 0x3a, 0x31, 0x39, 0x30, 0x38, 0x2f, 0x37, 0x27, 0x36, 0x26, 0x35, 0x25
};
static const uint8_t LIST_REFLECTION_COEFFICIENT[] = {
	0xba, 0x9f, 0xb9, 0x9e, 0xb8, 0x9d, 0xb7, 0x9c, 0xb6, 0x9b, 0xb5, 0x9a, 0xb4, 0x99
};
static const uint8_t LIST_DENSITY_COEFFICIENT[] = {
	0x7f, 0x7e, 0x7c, 0x7b, 0x85, 0x84, 0x82, 0x81, 0x8c, 0x8b, 0x89, 0x88, 0x98, 0x97, 0x8f, 0x8e
};
static const uint8_t LIST_DENSITY_ADDRESS[] = { 0x2a, 0x24, 0x2c, 0x28, 0x2e, 0x29, 0x34, 0x2b };
static const uint8_t LIST_HIGH_DAMP[] = { 0x78, 0x77, 0x79 };
static const uint8_t LIST_DRY_WET[] = { 0xad, 0xaf, 0xb1, 0xb2 };
static const uint8_t LIST_LOW_A[] = { 0x70, 0x6f, 0x71 };
static const uint8_t LIST_LOW_B[] = { 0x73, 0x72, 0x74 };

static uint16_t er_reflection_gain(int index) {
	const int i = (int16_t)index;
	return XG_REFLECTION_GAIN[i < 0 ? 0 : (i > 191 ? 191 : i)];
}

static void er_render(SS_XGDSPProgram *p, float *oL, float *oR, int n, double output_gain) {
	XGEarlyRef *e = ER_FROM_PROG(p);
	xg_var_mix_mono(p, n);
	float *memory = p->memory;
	const size_t mask = p->mask;
	const float *c = p->coefficients;
	const int32_t *t = p->taps;
	const float *mono = p->var_mono;
	const float *dryL = p->var_dry_left;
	const float *dryR = p->var_dry_right;
	const double outL = c[0xaf] * output_gain, outR = c[0xb2] * output_gain;
	const int32_t t24 = t[0x24], t25 = t[0x25], t26 = t[0x26], t27 = t[0x27], t28 = t[0x28];
	const int32_t t29 = t[0x29], t2a = t[0x2a], t2b = t[0x2b], t2c = t[0x2c], t2d = t[0x2d];
	const int32_t t2e = t[0x2e], t2f = t[0x2f], t30 = t[0x30], t31 = t[0x31], t32 = t[0x32];
	const int32_t t33 = t[0x33], t34 = t[0x34], t35 = t[0x35], t36 = t[0x36], t37 = t[0x37];
	const int32_t t38 = t[0x38], t39 = t[0x39], t3a = t[0x3a], t3b = t[0x3b], t3c = t[0x3c];
	const int32_t t3d = t[0x3d], t3e = t[0x3e];
	int pointer = p->pointer;
	double dampX = e->damp_x, dampY = e->damp_y;
	for(int i = 0; i < n; i++) {
		const double x = mono[i];
		const size_t k24 = (t24 + pointer) & mask;
		memory[(t2a + pointer) & mask] = (float)(c[0x7c] * x + memory[k24] * c[0x7b]);
		const size_t k28 = (t28 + pointer) & mask;
		const double diffused = c[0x7f] * x + memory[k24] * c[0x7e];
		memory[(t2c + pointer) & mask] = (float)(diffused * c[0x82] + memory[k28] * c[0x81]);
		const double second = memory[k28];
		const size_t k25 = (t25 + pointer) & mask;
		dampY = c[0x77] * dampX + c[0x78] * memory[k25] + c[0x79] * dampY;
		dampX = memory[k25];
		memory[(t2d + pointer) & mask] = (float)(c[0x86] * dampY + diffused * c[0x85] + second * c[0x84]);
		const double sumA =
			memory[k25] * c[0x99] +
			memory[(t26 + pointer) & mask] * c[0x9a] +
			memory[(t2f + pointer) & mask] * c[0x9c] +
			memory[(t31 + pointer) & mask] * c[0x9e] +
			memory[(t27 + pointer) & mask] * c[0x9b] +
			memory[(t30 + pointer) & mask] * c[0x9d] +
			memory[(t32 + pointer) & mask] * c[0x9f];
		const double sumB =
			memory[(t36 + pointer) & mask] * c[0xb5] +
			memory[(t38 + pointer) & mask] * c[0xb7] +
			memory[(t3a + pointer) & mask] * c[0xb9] +
			memory[(t35 + pointer) & mask] * c[0xb4] +
			memory[(t37 + pointer) & mask] * c[0xb6] +
			memory[(t39 + pointer) & mask] * c[0xb8] +
			memory[(t3b + pointer) & mask] * c[0xba];
		memory[(t3d + pointer) & mask] = (float)sumA;
		const double groupLeft = memory[(t3c + pointer) & mask] * c[0xbb] + sumB;
		memory[(t3e + pointer) & mask] = (float)sumB;
		const double groupRight = memory[(t33 + pointer) & mask] * c[0xa0] + sumA;
		const size_t k29 = (t29 + pointer) & mask;
		memory[(t2e + pointer) & mask] = (float)(c[0x89] * groupLeft + memory[k29] * c[0x88]);
		const double left = c[0x8c] * groupLeft + memory[k29] * c[0x8b];
		const size_t k2b = (t2b + pointer) & mask;
		memory[(t34 + pointer) & mask] = (float)(c[0x8f] * groupRight + memory[k2b] * c[0x8e]);
		const double right = c[0x98] * groupRight + memory[k2b] * c[0x97];
		oL[i] = (float)(outL * left + dryL[i] * output_gain);
		oR[i] = (float)(outR * right + dryR[i] * output_gain);
		pointer = (pointer - 1) & (int)mask;
	}
	p->pointer = pointer;
	e->damp_x = dampX;
	e->damp_y = dampY;
}

static void er_reset_state(SS_XGDSPProgram *p) {
	XGEarlyRef *e = ER_FROM_PROG(p);
	e->damp_x = e->damp_y = 0;
	xg_var_mono_reset_state(p);
}

static void er_reflections(SS_XGDSPProgram *p) {
	XGEarlyRef *e = ER_FROM_PROG(p);
	const int16_t *pp = p->params;
	uint16_t *a = p->address_words;
	uint16_t *w = p->coefficient_words;
	const int pattern = (pp[0] + e->preset->pattern_offset) * 28;
	const int scale = XG_ROOM_SCALE[pp[1]];
	const int liveness = XG_LIVENESS_OFFSET[pp[10]] - 0x80;
	const int start = (int16_t)(xg_to_address_100us(XG_DELAY_TABLE[pp[3]])) + xg_signed_address(p, 0x2d);
	for(int k = 0; k < 14; k++) {
		const int delay = (int)trunc((double)(xg_to_address_10us(XG_ER_PATTERNS[pattern + k * 2]) * scale) / 10.0) + start;
		int gain = 0;
		int address = 0xffff;
		if(delay <= 0xffff) {
			address = delay;
			const int level = XG_ER_PATTERNS[pattern + k * 2 + 1];
			gain = level < 1
				? (-er_reflection_gain(liveness - level)) & 0x3ff
				: er_reflection_gain(level + liveness);
		}
		a[LIST_REFLECTION_ADDRESS[k]] = (uint16_t)address;
		w[LIST_REFLECTION_COEFFICIENT[k]] = (uint16_t)gain;
	}
}

static void er_density(SS_XGDSPProgram *p) {
	XGEarlyRef *e = ER_FROM_PROG(p);
	const int16_t *pp = p->params;
	xg_density_allpasses(p, pp[11], pp[2], XG_DENSITY_ROW[e->preset->density_block * 6 + pp[0]],
	                     0, LIST_DENSITY_COEFFICIENT, LIST_DENSITY_ADDRESS);
}

static void er_convert(SS_XGDSPProgram *p, int param) {
	const int16_t *pp = p->params;
	uint16_t *w = p->coefficient_words;
	uint16_t *a = p->address_words;
	switch(param) {
		case 0:
			er_reflections(p);
			er_density(p);
			xg_push_coefficients(p, LIST_REFLECTION_COEFFICIENT, 14, 0);
			xg_push_addresses(p, LIST_REFLECTION_ADDRESS, 14, 0);
			xg_push_coefficients(p, LIST_DENSITY_COEFFICIENT, 16, 0);
			xg_push_addresses(p, LIST_DENSITY_ADDRESS, 8, 0);
			break;
		case 1: case 3:
			er_reflections(p);
			xg_push_coefficients(p, LIST_REFLECTION_COEFFICIENT, 14, 0);
			xg_push_addresses(p, LIST_REFLECTION_ADDRESS, 14, 0);
			break;
		case 2: {
			const int length = XG_DIFFUSION_ADDRESS[pp[2]];
			a[0x3c] = (uint16_t)((length + a[0x3d]) & 0xffff);
			a[0x33] = (uint16_t)((length + a[0x3e]) & 0xffff);
			const uint8_t la[] = { 0x3c, 0x33 };
			xg_push_addresses(p, la, 2, 0);
			er_density(p);
			const uint8_t lb[] = { 0x2b };
			xg_push_addresses(p, lb, 1, 0);
			break;
		}
		case 4: {
			w[0x86] = xg_feedback_word(pp[4]);
			const uint8_t l[] = { 0x86 };
			xg_push_coefficients(p, l, 1, 0);
			break;
		}
		case 5:
			xg_design_first_order(p, XG_FILTER_HIGHPASS, pp[5], 0x40, LIST_LOW_A, 0);
			break;
		case 6:
			xg_design_first_order(p, XG_FILTER_LOWPASS, pp[6], 0x40, LIST_LOW_B, 0);
			break;
		case 9: {
			const int mix = xg_mix_index(p);
			w[0xad] = w[0xb1] = (uint16_t)(XG_MIX_DRY[mix] & 0x3ff);
			w[0xaf] = w[0xb2] = (uint16_t)(XG_MIX_WET[mix] & 0x3ff);
			xg_push_coefficients(p, LIST_DRY_WET, 4, 0);
			break;
		}
		case 10:
			er_reflections(p);
			xg_push_coefficients(p, LIST_REFLECTION_COEFFICIENT, 14, 0);
			break;
		case 11:
			er_density(p);
			xg_push_coefficients(p, LIST_DENSITY_COEFFICIENT, 16, 0);
			break;
		case 12:
			xg_design_first_order(p, XG_FILTER_LOWPASS, XG_HIGH_DAMP_FREQUENCY[pp[12]], 0x40, LIST_HIGH_DAMP, 0);
			break;
		case 16:
			xg_var_mono_input_level(p);
			break;
		default: break;
	}
}

/* ── Creation ────────────────────────────────────────────────────────────── */

static const uint8_t INIT_ORDER_EQ3[] = { 0, 1, 4, 16 };
static const uint8_t CONN_EQ3[] = { 16 };
static const uint8_t INIT_ORDER_ER[] = { 0, 2, 4, 5, 6, 9, 12, 16 };
static const uint8_t CONN_ER[] = { 9, 16 };

static void mono_alloc(SS_XGDSPProgram *p, int mb) {
	p->var_input_left = (float *)calloc(mb, sizeof(float));
	p->var_input_right = (float *)calloc(mb, sizeof(float));
	p->var_mono = (float *)calloc(mb, sizeof(float));
	p->var_dry_left = (float *)calloc(mb, sizeof(float));
	p->var_dry_right = (float *)calloc(mb, sizeof(float));
}
static void mono_free(SS_XGDSPProgram *p) {
	free(p->var_input_left); free(p->var_input_right);
	free(p->var_mono); free(p->var_dry_left); free(p->var_dry_right);
}
static void mono_common(SS_XGDSPProgram *p, const XGMonoPresetDef *preset, double sr, int mb, float *mem, size_t memlen) {
	xg_program_init(p, sr, mb, mem, memlen, 2);
	p->words = preset->words; p->defaults = preset->defaults; p->type = preset->type;
	p->coefficient_list = XG_VAR_COEFFICIENT_LIST; p->coefficient_list_count = sizeof(XG_VAR_COEFFICIENT_LIST);
	p->address_list = XG_VAR_ADDRESS_LIST; p->address_list_count = sizeof(XG_VAR_ADDRESS_LIST);
	p->unwritten = XG_VAR_MONO_UNWRITTEN; p->unwritten_count = sizeof(XG_VAR_MONO_UNWRITTEN);
	p->prepare_input = xg_var_scale_prepare_input;
	p->push_hook = xg_var_mono_push_hook;
	mono_alloc(p, mb);
}

static SS_XGEffectProcessor *eq3_create(const XGMonoPresetDef *preset, double sr, int mb, float *mem, bool var) {
	(void)var;
	XGThreeBandEQ *e = (XGThreeBandEQ *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->preset = preset;
	mono_common(&e->base, preset, sr, mb, mem, 1);
	e->base.init_order = INIT_ORDER_EQ3; e->base.init_order_count = sizeof(INIT_ORDER_EQ3);
	e->base.connection_parameters = CONN_EQ3; e->base.connection_parameters_count = sizeof(CONN_EQ3);
	e->base.ranges[0][0] = 52; e->base.ranges[0][1] = 76;
	e->base.ranges[1][0] = 28; e->base.ranges[1][1] = 54;
	e->base.ranges[2][0] = 52; e->base.ranges[2][1] = 76;
	e->base.ranges[3][0] = 10; e->base.ranges[3][1] = 120;
	e->base.ranges[4][0] = 52; e->base.ranges[4][1] = 76;
	e->base.ranges[5][0] = 8; e->base.ranges[5][1] = 40;
	e->base.ranges[6][0] = 28; e->base.ranges[6][1] = 58;
	e->base.convert = eq3_convert; e->base.process = xg_variation_process;
	e->base.render = eq3_render; e->base.reset_state = xg_var_mono_reset_state;
	return &e->proc;
}

static SS_XGEffectProcessor *er_create(const XGMonoPresetDef *preset, double sr, int mb, float *mem, bool var) {
	(void)var;
	XGEarlyRef *e = (XGEarlyRef *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->preset = preset;
	size_t length = (size_t)ceil((XG_VAR_MEMORY_SIZE * sr) / XG_DSP_SAMPLE_RATE);
	size_t pow2 = 1; while(pow2 < length) pow2 <<= 1;
	mono_common(&e->base, preset, sr, mb, mem, pow2);
	e->base.init_order = INIT_ORDER_ER; e->base.init_order_count = sizeof(INIT_ORDER_ER);
	e->base.connection_parameters = CONN_ER; e->base.connection_parameters_count = sizeof(CONN_ER);
	/* ER_RANGES; gate types narrow param 0 to [0,1]. */
	e->base.ranges[0][0] = 0; e->base.ranges[0][1] = preset->pattern_offset >= 6 ? 1 : 5;
	e->base.ranges[1][0] = 0; e->base.ranges[1][1] = 44;
	e->base.ranges[2][0] = 0; e->base.ranges[2][1] = 10;
	e->base.ranges[3][0] = 0; e->base.ranges[3][1] = 63;
	e->base.ranges[4][0] = 1; e->base.ranges[4][1] = 127;
	e->base.ranges[5][0] = 0; e->base.ranges[5][1] = 52;
	e->base.ranges[6][0] = 34; e->base.ranges[6][1] = 60;
	e->base.ranges[10][0] = 0; e->base.ranges[10][1] = 10;
	e->base.ranges[11][0] = 0; e->base.ranges[11][1] = 3;
	e->base.ranges[12][0] = 1; e->base.ranges[12][1] = 10;
	e->base.convert = er_convert; e->base.process = xg_variation_process;
	e->base.render = er_render; e->base.reset_state = er_reset_state;
	return &e->proc;
}

#define MONO_PROC_WRAP(prefix, type, freefn) \
	static void prefix##_proc_reset(SS_XGEffectProcessor *self) { xg_program_reset(&((type *)self)->base); } \
	static void prefix##_proc_set(SS_XGEffectProcessor *self, int param, int value) { xg_program_set_parameter(&((type *)self)->base, param, value); } \
	static void prefix##_proc_process(SS_XGEffectProcessor *self, const float *iL, const float *iR, float *oL, float *oR, int n, bool ins) { \
		SS_XGDSPProgram *p = &((type *)self)->base; p->process(p, iL, iR, oL, oR, n, ins); } \
	static void prefix##_proc_free(SS_XGEffectProcessor *self) { type *x = (type *)self; mono_free(&x->base); free(x); }
MONO_PROC_WRAP(eq3, XGThreeBandEQ, mono_free)
MONO_PROC_WRAP(er, XGEarlyRef, mono_free)

SS_XGEffectProcessor *ss_xg_three_band_eq_create(double sr, int mb, float *mem, bool var) {
	SS_XGEffectProcessor *p = eq3_create(&XG_MONO_PRESETS[0], sr, mb, mem, var);
	if(p) { p->reset = eq3_proc_reset; p->set_parameter = eq3_proc_set; p->process = eq3_proc_process; p->free = eq3_proc_free; xg_program_reset(&((XGThreeBandEQ *)p)->base); }
	return p;
}
#define ER_CREATE_FN(name, idx) \
	SS_XGEffectProcessor *name(double sr, int mb, float *mem, bool var) { \
		SS_XGEffectProcessor *p = er_create(&XG_MONO_PRESETS[idx], sr, mb, mem, var); \
		if(p) { p->reset = er_proc_reset; p->set_parameter = er_proc_set; p->process = er_proc_process; p->free = er_proc_free; xg_program_reset(&((XGEarlyRef *)p)->base); } \
		return p; \
	}
ER_CREATE_FN(ss_xg_er1_create, 1)
ER_CREATE_FN(ss_xg_er2_create, 2)
ER_CREATE_FN(ss_xg_gate_reverb_create, 3)
ER_CREATE_FN(ss_xg_reverse_gate_create, 4)