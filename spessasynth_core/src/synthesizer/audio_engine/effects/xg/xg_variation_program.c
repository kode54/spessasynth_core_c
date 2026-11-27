/*
 * xg_variation_program.c
 * Base for the XG variation-only programs. Port of upstream
 * {xg_variation_program,xg_stereo_variation_program}.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <string.h>

#include "xg_variation_program.h"
#include "xg_dsp_tables.h"

const uint8_t XG_VAR_COEFFICIENT_LIST[79] = {
	0x6d, 0x6e, 0x6f, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78,
	0x79, 0x7a, 0x7b, 0x7c, 0x7d, 0x7e, 0x7f, 0x80, 0x81, 0x82, 0x83, 0x84,
	0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x8b, 0x8c, 0x8d, 0x8e, 0x8f, 0x90,
	0x91, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0x9b, 0x9c,
	0x9d, 0x9e, 0x9f, 0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8,
	0xa9, 0xaa, 0xab, 0xac, 0xad, 0xae, 0xaf, 0xb0, 0xb1, 0xb2, 0xb3, 0xb4,
	0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xbb
};
const uint8_t XG_VAR_ADDRESS_LIST[27] = {
	0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f,
	0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b,
	0x3c, 0x3d, 0x3e
};

/* Category 0 input EQ lists (b0, b1, a1) and the equalizeStereo order
 * (b1, b0, a1): left low, left high, right low, right high. */
static const uint8_t LIST_LOW_LEFT[] = { 0x7f, 0x7e, 0x80 };
static const uint8_t LIST_LOW_RIGHT[] = { 0x99, 0x98, 0x9a };
static const uint8_t LIST_HIGH_LEFT[] = { 0xa8, 0xa7, 0xa9 };
static const uint8_t LIST_HIGH_RIGHT[] = { 0x9c, 0x9b, 0x9d };
static const uint8_t LIST_EQUALIZER[] = {
	0x7e, 0x7f, 0x80, 0xa7, 0xa8, 0xa9, 0x98, 0x99, 0x9a, 0x9b, 0x9c, 0x9d
};

void xg_variation_process(SS_XGDSPProgram *p, const float *input_left, const float *input_right,
                          float *output_left, float *output_right, int sample_count, bool is_insertion) {
	xg_program_update_connection(p, is_insertion);
	const float gain = p->input_level *
		(is_insertion ? (float)XG_INSERTION_INPUT_LEVEL : (float)XG_STEREO_SEND_LEVEL);
	p->prepare_input(p, input_left, input_right, sample_count, gain);
	const float output_gain = is_insertion ? (float)XG_INSERTION_OUTPUT_GAIN : (float)XG_RETURN_GAIN;
	p->render(p, output_left, output_right, sample_count, output_gain);
	xg_advance_fade(p, sample_count, is_insertion ? 1.0f : (float)XG_VARIATION_INPUT_LEVEL);
}

/* Category 0 input stage: two-band EQ into the prepared var_input buffers. */
void xg_var_stereo_prepare_input(SS_XGDSPProgram *p, const float *input_left, const float *input_right,
                                 int sample_count, float gain) {
	xg_equalize_stereo(p, input_left, input_right, p->var_input_left, p->var_input_right,
	                   sample_count, gain, LIST_EQUALIZER, p->var_eq_state);
}

void xg_var_stereo_push_hook(SS_XGDSPProgram *p, const uint8_t *list, int count, int offset) {
	const double inverse = p->rate_inverse;
	const double depth_scale = (float)((double)p->rate_ratio * 2048.0);
	float *c = p->coefficients;
	for(int i = offset; i < offset + count; i++) {
		const int k = list[i];
		const double raw = c[k];
		switch(k) {
			case 0x71: case 0x7b: case 0x8a: case 0x8f:
				c[k] = fmaxf(0.0f, (float)(1.0 - raw * inverse * 4.0));
				break;
			case 0x72: case 0x7c: case 0x8b: case 0x90:
				c[k] = fminf(1.0f, (float)(raw * inverse * 4.0));
				break;
			case 0x75: case 0x76: case 0x85: case 0x86: case 0x95: case 0x96: case 0xa5:
				c[k] = (float)(raw * depth_scale);
				break;
			case 0x77:
				p->lfo_step = (int)trunc(raw * inverse * 16777216.0);
				p->lfo_step2 = (int)trunc((double)c[0x70] * c[0x6d] * raw * inverse * 16777216.0);
				break;
			case 0x6d: case 0x70:
				p->lfo_step2 = (int)trunc((double)c[0x77] * c[0x70] * c[0x6d] * inverse * 16777216.0);
				break;
			case 0x6e: p->lfo_offset1 = (int)trunc(raw * 4194304.0); break;
			case 0x79: p->lfo_offset2 = (int)trunc(raw * 4194304.0); break;
			case 0x74: p->lfo_offset3 = (int)trunc(raw * 4194304.0); break;
			case 0x84: p->lfo_offset4 = (int)trunc(raw * 4194304.0); break;
			case 0x88: p->lfo_offset5 = (int)trunc(raw * 4194304.0); break;
			case 0x8d: p->lfo_offset6 = (int)trunc(raw * 4194304.0); break;
			default: break;
		}
	}
}

void xg_var_design_damping(SS_XGDSPProgram *p, int damp, const uint8_t *list) {
	const double gain = XG_FILTER_GAIN_TBL[0x40];
	const double k = (float)((damp + 8) / 18.0);
	const double input = (float)(k * gain);
	const double feedback = (float)((float)(1.0 - k) * gain);
	p->coefficient_words[list[0]] = (uint16_t)((int)trunc(xg_biased_round(input * 512.0)) & 0x3ff);
	p->coefficient_words[list[1]] = (uint16_t)((int)trunc(xg_biased_round(feedback * 512.0)) & 0x3ff);
	xg_push_coefficients(p, list, 2, 0);
}

void xg_var_design_low_eq(SS_XGDSPProgram *p, int frequency, int gain, bool boosted) {
	const XGFilterShape shape = boosted ? XG_FILTER_LOWSHELF_BOOSTED : XG_FILTER_LOWSHELF;
	xg_design_first_order(p, shape, frequency, gain, LIST_LOW_LEFT, 0);
	xg_design_first_order(p, shape, frequency, gain, LIST_LOW_RIGHT, 0);
}

void xg_var_design_high_eq(SS_XGDSPProgram *p, int frequency, int gain) {
	xg_design_first_order(p, XG_FILTER_HIGHSHELF, frequency, gain, LIST_HIGH_LEFT, 0);
	xg_design_first_order(p, XG_FILTER_HIGHSHELF, frequency, gain, LIST_HIGH_RIGHT, 0);
}

void xg_var_lfo_rate(SS_XGDSPProgram *p, int rate) {
	p->coefficient_words[0x77] = XG_LFO_RATE[rate];
	const uint8_t l[] = { 0x77 };
	xg_push_coefficients(p, l, 1, 0);
}

void xg_var_shape_smooth_lfo(SS_XGDSPProgram *p, const uint8_t *list, bool doubled) {
	uint16_t *w = p->coefficient_words;
	const int rate = w[0x77];
	if(doubled) {
		const int exponent = (rate & 0x380) + 0x80;
		w[list[0]] = (uint16_t)rate;
		w[list[1]] = (uint16_t)(exponent < 0x380 ? exponent | (rate & 0x7f) : 0x37f);
	} else {
		w[list[0]] = (uint16_t)(((rate >> 1) & 0x3f) | (rate & 0x380));
		w[list[1]] = (uint16_t)rate;
	}
	w[list[2]] = 0x100;
	w[list[3]] = 0x3c0;
	xg_push_coefficients(p, list, 4, 0);
}

uint16_t xg_var_amplitude_depth(int value) {
	if(value == 127) return 0x201;
	if(value == -127) return 0x1ff;
	return (uint16_t)(-((value * 0x200) / 0x7f) & 0x3ff);
}

uint16_t xg_var_pitch_depth(int value) {
	return (uint16_t)((value * 0x80) / 0x7f);
}