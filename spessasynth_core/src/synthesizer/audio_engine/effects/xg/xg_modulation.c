/*
 * xg_modulation.c
 * Category-0 variation modulation programs: SYMPHONIC, ROTARY SPEAKER and
 * 2-BAND EQ. Port of upstream dsp/symphonic/symphonic.ts,
 * dsp/rotary/rotary_speaker.ts and dsp/equalizer/two_band_eq.ts.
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

static const uint8_t LIST_SHAPE_A[] = { 0x72, 0x71, 0x6f, 0x73 };
static const uint8_t LIST_SHAPE_B[] = { 0x7c, 0x7b, 0x7a, 0x7d };
static const uint8_t LIST_SHAPE_C[] = { 0x8b, 0x8a, 0x89, 0x8c };
static const uint8_t LIST_SHAPE_D[] = { 0x90, 0x8f, 0x8e, 0x91 };

/* ── SYMPHONIC ───────────────────────────────────────────────────────────── */

typedef struct {
	SS_XGEffectProcessor proc;
	SS_XGDSPProgram base;
	const XGVar0PresetDef *preset;
	uint32_t lfo_phase2;
	double smooth_a, smooth_b, smooth_c;
	int lfo_counter;
	int int_a, int_b, int_c;
	double frac_a, frac_b, frac_c;
} XGSymphonic;

#define SYM_FROM_PROG(p) ((XGSymphonic *)((char *)(p) - offsetof(XGSymphonic, base)))

static void sym_render(SS_XGDSPProgram *p, float *oL, float *oR, int n, double output_gain) {
	XGSymphonic *s = SYM_FROM_PROG(p);
	float *memory = p->memory;
	const size_t mask = p->mask;
	const float *c = p->coefficients;
	const int32_t *t = p->taps;
	const int32_t tapA = t[0x28], tapB = t[0x2d], tapC = t[0x33], writeL = t[0x3a], writeR = t[0x3b];
	const double rightToL = c[0xaa], rightToR = c[0xad];
	const double dryL = c[0xb2] * output_gain, wetAL = c[0xb4] * output_gain, wetCL = c[0xb5] * output_gain;
	const double dryR = c[0xb8] * output_gain, wetBR = c[0xb9] * output_gain, wetCR = c[0xba] * output_gain;
	const int step = p->lfo_step, step2 = p->lfo_step2;
	const int o1 = p->lfo_offset1, o2 = p->lfo_offset2, o3 = p->lfo_offset3;
	const int o4 = p->lfo_offset4, o5 = p->lfo_offset5, o6 = p->lfo_offset6;
	const float *inL = p->var_input_left;
	const float *inR = p->var_input_right;
	int pointer = p->pointer;
	uint32_t phase = p->lfo_phase, phase2 = s->lfo_phase2;
	int lfo_counter = s->lfo_counter;
	double smoothA = s->smooth_a, smoothB = s->smooth_b, smoothC = s->smooth_c;
	int intA = s->int_a, intB = s->int_b, intC = s->int_c;
	double fracA = s->frac_a, fracB = s->frac_b, fracC = s->frac_c;
	for(int i = 0; i < n; i++) {
		if((lfo_counter++ & 3) == 0) {
			phase = (phase + (uint32_t)step) & XG_PHASE_MASK;
			phase2 = (phase2 + (uint32_t)step2) & XG_PHASE_MASK;
			const double shapeA = xg_chop32((double)xg_triangle((phase - (uint32_t)o1) & XG_PHASE_MASK) * XG_TRIANGLE_SCALE - c[0x6f]);
			const double shapeB = xg_chop32((double)xg_triangle((phase - (uint32_t)o2) & XG_PHASE_MASK) * XG_TRIANGLE_SCALE - c[0x7a]);
			const double shapeC = xg_chop32((double)xg_triangle((phase - (uint32_t)o5) & XG_PHASE_MASK) * XG_TRIANGLE_SCALE - c[0x89]);
			smoothA = xg_chop32(xg_chop32(shapeA * c[0x72]) + xg_chop32(c[0x71] * smoothA));
			smoothB = xg_chop32(xg_chop32(shapeB * c[0x7c]) + xg_chop32(c[0x7b] * smoothB));
			smoothC = xg_chop32(xg_chop32(shapeC * c[0x8b]) + xg_chop32(c[0x8a] * smoothC));
			const double vA = xg_chop32(xg_chop32(xg_chop32(smoothA - c[0x73]) * c[0x75]) * 4 +
				xg_chop32((double)xg_triangle((phase2 - (uint32_t)o3) & XG_PHASE_MASK) * c[0x76]) * XG_TRIANGLE_SCALE);
			const double vB = xg_chop32(xg_chop32(xg_chop32(smoothB - c[0x7d]) * c[0x85]) * 4 +
				xg_chop32((double)xg_triangle((phase2 - (uint32_t)o4) & XG_PHASE_MASK) * c[0x86]) * XG_TRIANGLE_SCALE);
			const double vC = xg_chop32(xg_chop32(xg_chop32(smoothC - c[0x8c]) * c[0x95]) * 4 +
				xg_chop32((double)xg_triangle((phase2 - (uint32_t)o6) & XG_PHASE_MASK) * c[0x96]) * XG_TRIANGLE_SCALE);
			intA = (int)trunc(vA); intB = (int)trunc(vB); intC = (int)trunc(vC);
			fracA = xg_chop32(vA - intA); fracB = xg_chop32(vB - intB); fracC = xg_chop32(vC - intC);
		}
		size_t k = (size_t)(tapA + pointer + intA) & mask;
		const double a = ((double)memory[(k + 1) & mask] - memory[k]) * fracA + memory[k];
		k = (size_t)(tapB + pointer + intB) & mask;
		const double b = ((double)memory[(k + 1) & mask] - memory[k]) * fracB + memory[k];
		k = (size_t)(tapC + pointer + intC) & mask;
		const double sc = ((double)memory[(k + 1) & mask] - memory[k]) * fracC + memory[k];
		const double l = inL[i], r = inR[i];
		memory[(writeR + pointer) & mask] = (float)(rightToR * r);
		memory[(writeL + pointer) & mask] = (float)(rightToL * r + l);
		oL[i] = (float)(dryL * l + a * wetAL + sc * wetCL);
		oR[i] = (float)(dryR * r + b * wetBR + sc * wetCR);
		pointer = (pointer - 1) & (int)mask;
	}
	p->pointer = pointer;
	p->lfo_phase = phase;
	s->lfo_phase2 = phase2;
	s->lfo_counter = lfo_counter & 3;
	s->smooth_a = smoothA; s->smooth_b = smoothB; s->smooth_c = smoothC;
	s->int_a = intA; s->frac_a = fracA; s->int_b = intB; s->frac_b = fracB; s->int_c = intC; s->frac_c = fracC;
}

static void sym_reset_state(SS_XGDSPProgram *p) {
	XGSymphonic *s = SYM_FROM_PROG(p);
	s->lfo_phase2 = 0;
	s->smooth_a = s->smooth_b = s->smooth_c = 0;
	s->lfo_counter = 0;
	s->int_a = s->int_b = s->int_c = 0;
	s->frac_a = s->frac_b = s->frac_c = 0;
	memset(p->var_eq_state, 0, sizeof(p->var_eq_state));
	p->lfo_phase = 0;
}

static void sym_convert(SS_XGDSPProgram *p, int param) {
	const int16_t *pp = p->params;
	uint16_t *w = p->coefficient_words;
	static const uint8_t LIST_TAPS[] = { 0x28, 0x29, 0x33, 0x34, 0x2d, 0x2e };
	static const uint8_t LIST_OUTPUT[] = { 0xb2, 0xb4, 0xb5, 0xb8, 0xb9, 0xba };
	switch(param) {
		case 0:
			xg_var_lfo_rate(p, pp[0]);
			xg_var_shape_smooth_lfo(p, LIST_SHAPE_A, false);
			xg_var_shape_smooth_lfo(p, LIST_SHAPE_B, false);
			xg_var_shape_smooth_lfo(p, LIST_SHAPE_C, false);
			break;
		case 1: {
			const uint16_t slow = xg_var_pitch_depth((pp[1] * 5) >> 2);
			const uint16_t fast = xg_var_pitch_depth((pp[1] * 3) >> 3);
			w[0x75] = w[0x85] = w[0x95] = slow;
			w[0x76] = w[0x86] = w[0x96] = fast;
			const uint8_t l[] = { 0x75, 0x85, 0x95, 0x76, 0x86, 0x96 };
			xg_push_coefficients(p, l, 6, 0);
			break;
		}
		case 2: {
			uint16_t *a = p->address_words;
			const int delay = (int16_t)(xg_to_address_100us(XG_DELAY_OFFSET[pp[2]]));
			const int base = xg_signed_address(p, 0x3a) + delay;
			a[0x28] = (uint16_t)(base + 1);
			a[0x29] = (uint16_t)(base + 2);
			a[0x33] = (uint16_t)(base + 0x41);
			a[0x34] = (uint16_t)(base + 0x42);
			a[0x2d] = (uint16_t)(base + 0x81);
			a[0x2e] = (uint16_t)(base + 0x82);
			xg_push_addresses(p, LIST_TAPS, 6, 0);
			break;
		}
		case 5: case 6:
			xg_var_design_low_eq(p, pp[5], pp[6], false);
			break;
		case 7: case 8:
			xg_var_design_high_eq(p, pp[7], pp[8]);
			break;
		case 9: {
			const int mix = xg_mix_index(p);
			int wet = XG_PAN_RIGHT[mix];
			if(p->insertion) wet >>= 1;
			w[0xb2] = w[0xb8] = (uint16_t)XG_PAN_LEFT[mix];
			w[0xb4] = w[0xb5] = w[0xb9] = w[0xba] = (uint16_t)((37 * ((wet * 10) / 7)) >> 6);
			xg_push_coefficients(p, LIST_OUTPUT, 6, 0);
			break;
		}
		default: break;
	}
}

/* ── ROTARY SPEAKER ──────────────────────────────────────────────────────── */

typedef struct {
	SS_XGEffectProcessor proc;
	SS_XGDSPProgram base;
	const XGVar0PresetDef *preset;
	uint32_t lfo_phase2;
	double smooth_a, smooth_b, smooth_c, smooth_d;
	int lfo_counter;
	int int_a, int_b, int_c, int_d;
	double frac_a, frac_b, frac_c, frac_d;
	double amp_a, amp_b, amp_c;
} XGRotary;

#define ROT_FROM_PROG(p) ((XGRotary *)((char *)(p) - offsetof(XGRotary, base)))

static void rot_render(SS_XGDSPProgram *p, float *oL, float *oR, int n, double output_gain) {
	XGRotary *r = ROT_FROM_PROG(p);
	float *memory = p->memory;
	const size_t mask = p->mask;
	const float *c = p->coefficients;
	const int32_t *t = p->taps;
	const int32_t tapA = t[0x28], tapB = t[0x2d], tapC = t[0x33], tapD = t[0x38];
	const int32_t writeL = t[0x3a], writeR = t[0x3b];
	const double rightToL = c[0xaa], rightToR = c[0xad];
	const double dryL = c[0xb2] * output_gain, wetAL = c[0xb4] * output_gain, wetCL = c[0xb5] * output_gain, wetDL = c[0xb6] * output_gain;
	const double dryR = c[0xb8] * output_gain, wetBR = c[0xb9] * output_gain, wetCR = c[0xba] * output_gain, wetDR = c[0xbb] * output_gain;
	const int step = p->lfo_step, step2 = p->lfo_step2;
	const int o1 = p->lfo_offset1, o2 = p->lfo_offset2, o5 = p->lfo_offset5, o6 = p->lfo_offset6;
	const float *inL = p->var_input_left;
	const float *inR = p->var_input_right;
	int pointer = p->pointer;
	uint32_t phase = p->lfo_phase, phase2 = r->lfo_phase2;
	int lfo_counter = r->lfo_counter;
	double smoothA = r->smooth_a, smoothB = r->smooth_b, smoothC = r->smooth_c, smoothD = r->smooth_d;
	int intA = r->int_a, intB = r->int_b, intC = r->int_c, intD = r->int_d;
	double fracA = r->frac_a, fracB = r->frac_b, fracC = r->frac_c, fracD = r->frac_d;
	double ampA = r->amp_a, ampB = r->amp_b, ampC = r->amp_c;
	for(int i = 0; i < n; i++) {
		if((lfo_counter++ & 3) == 0) {
			phase = (phase + (uint32_t)step) & XG_PHASE_MASK;
			phase2 = (phase2 + (uint32_t)step2) & XG_PHASE_MASK;
			const double shapeA = xg_chop32((double)xg_triangle((phase - (uint32_t)o1) & XG_PHASE_MASK) * XG_TRIANGLE_SCALE - c[0x6f]);
			const double shapeB = xg_chop32((double)xg_triangle((phase - (uint32_t)o2) & XG_PHASE_MASK) * XG_TRIANGLE_SCALE - c[0x7a]);
			const double shapeC = xg_chop32((double)xg_triangle((phase - (uint32_t)o5) & XG_PHASE_MASK) * XG_TRIANGLE_SCALE - c[0x89]);
			const double shapeD = xg_chop32((double)xg_triangle((phase2 - (uint32_t)o6) & XG_PHASE_MASK) * XG_TRIANGLE_SCALE - c[0x8e]);
			smoothA = xg_chop32(xg_chop32(shapeA * c[0x72]) + xg_chop32(c[0x71] * smoothA));
			smoothB = xg_chop32(xg_chop32(shapeB * c[0x7c]) + xg_chop32(c[0x7b] * smoothB));
			smoothC = xg_chop32(xg_chop32(shapeC * c[0x8b]) + xg_chop32(c[0x8a] * smoothC));
			smoothD = xg_chop32(xg_chop32(shapeD * c[0x90]) + xg_chop32(c[0x8f] * smoothD));
			const double xA = xg_chop32(smoothA - c[0x73]) * 4;
			const double xB = xg_chop32(smoothB - c[0x7d]) * 4;
			const double xC = xg_chop32(smoothC - c[0x8c]) * 4;
			const double xD = xg_chop32(smoothD - c[0x91]) * 4;
			const double vA = xg_chop32(xA * c[0x75]);
			const double vB = xg_chop32(xB * c[0x85]);
			const double vC = xg_chop32(xC * c[0x95]);
			const double vD = xg_chop32(xD * c[0xa5]);
			ampA = xg_chop32(xg_chop32(xA * c[0x83]) + 1);
			ampB = xg_chop32(xg_chop32(xB * c[0x94]) + 1);
			ampC = xg_chop32(xg_chop32(xC * c[0xa4]) + 1);
			intA = (int)trunc(vA); intB = (int)trunc(vB); intC = (int)trunc(vC); intD = (int)trunc(vD);
			fracA = xg_chop32(vA - intA); fracB = xg_chop32(vB - intB); fracC = xg_chop32(vC - intC); fracD = xg_chop32(vD - intD);
		}
		size_t k = (size_t)(tapA + pointer + intA) & mask;
		const double a = (((double)memory[(k + 1) & mask] - memory[k]) * fracA + memory[k]) * ampA;
		k = (size_t)(tapB + pointer + intB) & mask;
		const double b = (((double)memory[(k + 1) & mask] - memory[k]) * fracB + memory[k]) * ampB;
		k = (size_t)(tapC + pointer + intC) & mask;
		const double sc = (((double)memory[(k + 1) & mask] - memory[k]) * fracC + memory[k]) * ampC;
		k = (size_t)(tapD + pointer + intD) & mask;
		const double d = ((double)memory[(k + 1) & mask] - memory[k]) * fracD + memory[k];
		const double l = inL[i], rr = inR[i];
		memory[(writeR + pointer) & mask] = (float)(rightToR * rr);
		memory[(writeL + pointer) & mask] = (float)(rightToL * rr + l);
		oL[i] = (float)(dryL * l + a * wetAL + sc * wetCL + d * wetDL);
		oR[i] = (float)(dryR * rr + b * wetBR + sc * wetCR + d * wetDR);
		pointer = (pointer - 1) & (int)mask;
	}
	p->pointer = pointer;
	p->lfo_phase = phase;
	r->lfo_phase2 = phase2;
	r->lfo_counter = lfo_counter & 3;
	r->smooth_a = smoothA; r->smooth_b = smoothB; r->smooth_c = smoothC; r->smooth_d = smoothD;
	r->int_a = intA; r->frac_a = fracA; r->int_b = intB; r->frac_b = fracB;
	r->int_c = intC; r->frac_c = fracC; r->int_d = intD; r->frac_d = fracD;
	r->amp_a = ampA; r->amp_b = ampB; r->amp_c = ampC;
}

static void rot_reset_state(SS_XGDSPProgram *p) {
	XGRotary *r = ROT_FROM_PROG(p);
	r->lfo_phase2 = 0;
	r->smooth_a = r->smooth_b = r->smooth_c = r->smooth_d = 0;
	r->lfo_counter = 0;
	r->int_a = r->int_b = r->int_c = r->int_d = 0;
	r->frac_a = r->frac_b = r->frac_c = r->frac_d = 0;
	r->amp_a = r->amp_b = r->amp_c = 1;
	memset(p->var_eq_state, 0, sizeof(p->var_eq_state));
	p->lfo_phase = 0;
}

static void rot_convert(SS_XGDSPProgram *p, int param) {
	const int16_t *pp = p->params;
	uint16_t *w = p->coefficient_words;
	static const uint8_t LIST_OUTPUT[] = { 0xb2, 0xb4, 0xb5, 0xb8, 0xb9, 0xbb, 0xb6, 0xba };
	switch(param) {
		case 0:
			xg_var_lfo_rate(p, pp[0]);
			xg_var_shape_smooth_lfo(p, LIST_SHAPE_A, false);
			xg_var_shape_smooth_lfo(p, LIST_SHAPE_B, false);
			xg_var_shape_smooth_lfo(p, LIST_SHAPE_C, false);
			xg_var_shape_smooth_lfo(p, LIST_SHAPE_D, true);
			break;
		case 1: {
			const uint16_t amplitude = xg_var_amplitude_depth(pp[1] < 0x20 ? pp[1] << 2 : 0x7f);
			const uint16_t pitch = xg_var_pitch_depth(pp[1] >> 1);
			w[0x83] = w[0x94] = w[0xa4] = amplitude;
			w[0x75] = w[0x85] = w[0x95] = w[0xa5] = pitch;
			const uint8_t l[] = { 0x83, 0x94, 0xa4, 0x75, 0x85, 0x95, 0xa5 };
			xg_push_coefficients(p, l, 7, 0);
			break;
		}
		case 5: case 6:
			xg_var_design_low_eq(p, pp[5], pp[6], !p->insertion);
			break;
		case 7: case 8:
			xg_var_design_high_eq(p, pp[7], pp[8]);
			break;
		case 9: {
			const int mix = xg_mix_index(p);
			int wet = XG_PAN_RIGHT[mix];
			if(p->insertion) wet = (wet * 7) / 10;
			w[0xb2] = w[0xb8] = (uint16_t)XG_PAN_LEFT[mix];
			w[0xb4] = w[0xb5] = w[0xb6] = (uint16_t)((56 * wet) >> 6);
			w[0xb9] = w[0xba] = w[0xbb] = (uint16_t)((56 * wet) >> 6);
			xg_push_coefficients(p, LIST_OUTPUT, 8, 0);
			break;
		}
		default: break;
	}
}

/* ── 2-BAND EQ ───────────────────────────────────────────────────────────── */

typedef struct {
	SS_XGEffectProcessor proc;
	SS_XGDSPProgram base;
	const XGVar0PresetDef *preset;
} XGTwoBandEQ;

static void eq_render(SS_XGDSPProgram *p, float *oL, float *oR, int n, double output_gain) {
	const float *inL = p->var_input_left;
	const float *inR = p->var_input_right;
	for(int i = 0; i < n; i++) {
		oL[i] = (float)(inL[i] * output_gain);
		oR[i] = (float)(inR[i] * output_gain);
	}
}

static void eq_reset_state(SS_XGDSPProgram *p) {
	memset(p->var_eq_state, 0, sizeof(p->var_eq_state));
	p->lfo_phase = 0;
}

static void eq_convert(SS_XGDSPProgram *p, int param) {
	const int16_t *pp = p->params;
	switch(param) {
		case 0: case 1: xg_var_design_low_eq(p, pp[0], pp[1], false); break;
		case 2: case 3: xg_var_design_high_eq(p, pp[2], pp[3]); break;
		default: break;
	}
}

/* ── Creation ────────────────────────────────────────────────────────────── */

static const uint8_t INIT_ORDER_SYM[] = { 0, 1, 2, 5, 7, 9 };
static const uint8_t INIT_ORDER_ROT[] = { 0, 1, 5, 7, 9 };
static const uint8_t INIT_ORDER_EQ[] = { 0, 2 };
static const uint8_t CONN_SYM[] = { 9 };
static const uint8_t CONN_ROT[] = { 5, 9 };

static void mod_set_ranges(SS_XGDSPProgram *p) {
	p->ranges[5][0] = 8; p->ranges[5][1] = 40;
	p->ranges[6][0] = 52; p->ranges[6][1] = 76;
	p->ranges[7][0] = 28; p->ranges[7][1] = 58;
	p->ranges[8][0] = 52; p->ranges[8][1] = 76;
}

static SS_XGEffectProcessor *sym_create(const XGVar0PresetDef *preset, double sr, int mb, float *mem, bool var) {
	(void)var;
	XGSymphonic *s = (XGSymphonic *)calloc(1, sizeof(*s));
	if(!s) return NULL;
	size_t length = (size_t)ceil((XG_VAR_MEMORY_SIZE * sr) / XG_DSP_SAMPLE_RATE);
	size_t pow2 = 1; while(pow2 < length) pow2 <<= 1;
	xg_program_init(&s->base, sr, mb, mem, pow2, 0);
	s->preset = preset;
	s->base.var_input_left = (float *)calloc(mb, sizeof(float));
	s->base.var_input_right = (float *)calloc(mb, sizeof(float));
	s->base.type = preset->type; s->base.words = preset->words; s->base.defaults = preset->defaults;
	s->base.coefficient_list = XG_VAR_COEFFICIENT_LIST; s->base.coefficient_list_count = sizeof(XG_VAR_COEFFICIENT_LIST);
	s->base.address_list = XG_VAR_ADDRESS_LIST; s->base.address_list_count = sizeof(XG_VAR_ADDRESS_LIST);
	s->base.init_order = INIT_ORDER_SYM; s->base.init_order_count = sizeof(INIT_ORDER_SYM);
	s->base.connection_parameters = CONN_SYM; s->base.connection_parameters_count = sizeof(CONN_SYM);
	mod_set_ranges(&s->base);
	s->base.convert = sym_convert; s->base.process = xg_variation_process;
	s->base.prepare_input = xg_var_stereo_prepare_input; s->base.render = sym_render;
	s->base.reset_state = sym_reset_state; s->base.push_hook = xg_var_stereo_push_hook;
	return &s->proc;
}

static SS_XGEffectProcessor *rot_create(const XGVar0PresetDef *preset, double sr, int mb, float *mem, bool var) {
	(void)var;
	XGRotary *r = (XGRotary *)calloc(1, sizeof(*r));
	if(!r) return NULL;
	size_t length = (size_t)ceil((XG_VAR_MEMORY_SIZE * sr) / XG_DSP_SAMPLE_RATE);
	size_t pow2 = 1; while(pow2 < length) pow2 <<= 1;
	xg_program_init(&r->base, sr, mb, mem, pow2, 0);
	r->preset = preset;
	r->base.var_input_left = (float *)calloc(mb, sizeof(float));
	r->base.var_input_right = (float *)calloc(mb, sizeof(float));
	r->base.type = preset->type; r->base.words = preset->words; r->base.defaults = preset->defaults;
	r->base.coefficient_list = XG_VAR_COEFFICIENT_LIST; r->base.coefficient_list_count = sizeof(XG_VAR_COEFFICIENT_LIST);
	r->base.address_list = XG_VAR_ADDRESS_LIST; r->base.address_list_count = sizeof(XG_VAR_ADDRESS_LIST);
	r->base.init_order = INIT_ORDER_ROT; r->base.init_order_count = sizeof(INIT_ORDER_ROT);
	r->base.connection_parameters = CONN_ROT; r->base.connection_parameters_count = sizeof(CONN_ROT);
	mod_set_ranges(&r->base);
	r->base.convert = rot_convert; r->base.process = xg_variation_process;
	r->base.prepare_input = xg_var_stereo_prepare_input; r->base.render = rot_render;
	r->base.reset_state = rot_reset_state; r->base.push_hook = xg_var_stereo_push_hook;
	return &r->proc;
}

static SS_XGEffectProcessor *eq_create(const XGVar0PresetDef *preset, double sr, int mb, float *mem, bool var) {
	(void)var;
	XGTwoBandEQ *e = (XGTwoBandEQ *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	xg_program_init(&e->base, sr, mb, mem, 1, 0);
	e->preset = preset;
	e->base.var_input_left = (float *)calloc(mb, sizeof(float));
	e->base.var_input_right = (float *)calloc(mb, sizeof(float));
	e->base.type = preset->type; e->base.words = preset->words; e->base.defaults = preset->defaults;
	e->base.coefficient_list = XG_VAR_COEFFICIENT_LIST; e->base.coefficient_list_count = sizeof(XG_VAR_COEFFICIENT_LIST);
	e->base.address_list = XG_VAR_ADDRESS_LIST; e->base.address_list_count = sizeof(XG_VAR_ADDRESS_LIST);
	e->base.init_order = INIT_ORDER_EQ; e->base.init_order_count = sizeof(INIT_ORDER_EQ);
	e->base.ranges[0][0] = 8; e->base.ranges[0][1] = 40;
	e->base.ranges[1][0] = 52; e->base.ranges[1][1] = 76;
	e->base.ranges[2][0] = 28; e->base.ranges[2][1] = 58;
	e->base.ranges[3][0] = 52; e->base.ranges[3][1] = 76;
	e->base.convert = eq_convert; e->base.process = xg_variation_process;
	e->base.prepare_input = xg_var_stereo_prepare_input; e->base.render = eq_render;
	e->base.reset_state = eq_reset_state; e->base.push_hook = xg_var_stereo_push_hook;
	return &e->proc;
}

#define MOD_PROC_WRAP(prefix, type) \
	static void prefix##_proc_reset(SS_XGEffectProcessor *self) { xg_program_reset(&((type *)self)->base); } \
	static void prefix##_proc_set(SS_XGEffectProcessor *self, int param, int value) { xg_program_set_parameter(&((type *)self)->base, param, value); } \
	static void prefix##_proc_process(SS_XGEffectProcessor *self, const float *iL, const float *iR, float *oL, float *oR, int n, bool ins) { \
		SS_XGDSPProgram *p = &((type *)self)->base; p->process(p, iL, iR, oL, oR, n, ins); } \
	static void prefix##_proc_free(SS_XGEffectProcessor *self) { type *x = (type *)self; free(x->base.var_input_left); free(x->base.var_input_right); free(x); }
MOD_PROC_WRAP(sym, XGSymphonic)
MOD_PROC_WRAP(rot, XGRotary)
MOD_PROC_WRAP(eq, XGTwoBandEQ)

SS_XGEffectProcessor *ss_xg_symphonic_create(double sr, int mb, float *mem, bool var) {
	SS_XGEffectProcessor *p = sym_create(&XG_VAR0_PRESETS[2], sr, mb, mem, var);
	if(p) { p->reset = sym_proc_reset; p->set_parameter = sym_proc_set; p->process = sym_proc_process; p->free = sym_proc_free; xg_program_reset(&((XGSymphonic *)p)->base); }
	return p;
}
SS_XGEffectProcessor *ss_xg_rotary_create(double sr, int mb, float *mem, bool var) {
	SS_XGEffectProcessor *p = rot_create(&XG_VAR0_PRESETS[3], sr, mb, mem, var);
	if(p) { p->reset = rot_proc_reset; p->set_parameter = rot_proc_set; p->process = rot_proc_process; p->free = rot_proc_free; xg_program_reset(&((XGRotary *)p)->base); }
	return p;
}
SS_XGEffectProcessor *ss_xg_two_band_eq_create(double sr, int mb, float *mem, bool var) {
	SS_XGEffectProcessor *p = eq_create(&XG_VAR0_PRESETS[4], sr, mb, mem, var);
	if(p) { p->reset = eq_proc_reset; p->set_parameter = eq_proc_set; p->process = eq_proc_process; p->free = eq_proc_free; xg_program_reset(&((XGTwoBandEQ *)p)->base); }
	return p;
}