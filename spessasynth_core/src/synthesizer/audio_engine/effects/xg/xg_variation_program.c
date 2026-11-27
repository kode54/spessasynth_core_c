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

void xg_var_scale_prepare_input(SS_XGDSPProgram *p, const float *input_left, const float *input_right,
                                int sample_count, float gain) {
	for(int i = 0; i < sample_count; i++) {
		p->var_input_left[i] = input_left[i] * gain;
		p->var_input_right[i] = input_right[i] * gain;
	}
}

/* ── Category-2 mono base ────────────────────────────────────────────────── */

const uint8_t XG_VAR_MONO_UNWRITTEN[5] = { 0x75, 0x7a, 0x7d, 0x80, 0xae };
static const uint8_t LIST_MONO_INPUT[] = { 0x6d, 0x6e };

void xg_var_mono_push_hook(SS_XGDSPProgram *p, const uint8_t *list, int count, int offset) {
	if(!p->push_enabled) return;
	for(int i = offset; i < offset + count; i++) {
		const int k = list[i];
		if(k == 0x76 || k == 0x7a || k == 0x7d || k == 0x80) {
			p->coefficients[0x76] = (float)((float)((float)(
				(double)xg_raw_coefficient(p, 0x80) * xg_raw_coefficient(p, 0x7d))
				* xg_raw_coefficient(p, 0x7a)) * xg_raw_coefficient(p, 0x76));
			return;
		}
	}
}

void xg_var_mix_mono(SS_XGDSPProgram *p, int sample_count) {
	const float *c = p->coefficients;
	const float *inL = p->var_input_left;
	const float *inR = p->var_input_right;
	float *mono = p->var_mono;
	const double dryLeftGain = c[0xad], dryRightGain = c[0xb1];
	const double leftGain = c[0x6d], rightGain = c[0x6e];
	const double b1A = c[0x6f], b0A = c[0x70], a1A = c[0x71];
	const double b1B = c[0x72], b0B = c[0x73], a1B = c[0x74];
	double monoX = p->mono_x, monoY = p->mono_y, monoShelfY = p->mono_shelf_y;
	for(int i = 0; i < sample_count; i++) {
		const double l = inL[i], r = inR[i];
		p->var_dry_left[i] = (float)(dryLeftGain * l);
		p->var_dry_right[i] = (float)(dryRightGain * r);
		const double x = rightGain * r + leftGain * l;
		const double y = b1A * monoX + b0A * x + a1A * monoY;
		monoShelfY = y * b0B + b1B * monoY + a1B * monoShelfY;
		monoX = x;
		monoY = y;
		mono[i] = (float)monoShelfY;
	}
	p->mono_x = monoX; p->mono_y = monoY; p->mono_shelf_y = monoShelfY;
}

void xg_var_filter_output(SS_XGDSPProgram *p, float *buffer, int sample_count) {
	const float *c = p->coefficients;
	const double hb1 = c[0xa2], hb0 = c[0xa3], ha1 = c[0xa4];
	const double ma2 = c[0xa5], ma1 = c[0xa6], mb2 = c[0xa7], mb1 = c[0xa8], mb0 = c[0xa9];
	const double sb1 = c[0xaa], sb0 = c[0xab], sa1 = c[0xac];
	double postX = p->post_x, postY = p->post_y, peakX2 = p->peak_x2;
	double peakY = p->peak_y, peakY2 = p->peak_y2, postShelfY = p->post_shelf_y;
	for(int i = 0; i < sample_count; i++) {
		const double x = buffer[i];
		const double first = ha1 * postY + hb1 * postX + hb0 * x;
		postX = x;
		const double peak = ma2 * peakY2 + ma1 * peakY + mb2 * peakX2 + mb1 * postY + mb0 * first;
		peakX2 = postY;
		postY = first;
		postShelfY = sb1 * peakY + peak * sb0 + sa1 * postShelfY;
		peakY2 = peakY;
		peakY = peak;
		buffer[i] = (float)postShelfY;
	}
	p->post_x = postX; p->post_y = postY; p->peak_x2 = peakX2;
	p->peak_y = peakY; p->peak_y2 = peakY2; p->post_shelf_y = postShelfY;
}

void xg_var_mix_output(SS_XGDSPProgram *p, const float *buffer, float *output_left, float *output_right,
                       int sample_count, float output_gain) {
	const double outL = p->coefficients[0xb0], outR = p->coefficients[0xb3];
	const float *dryL = p->var_dry_left;
	const float *dryR = p->var_dry_right;
	for(int i = 0; i < sample_count; i++) {
		const double y = buffer[i];
		output_left[i] = (float)((outL * y + dryL[i]) * output_gain);
		output_right[i] = (float)((outR * y + dryR[i]) * output_gain);
	}
}

void xg_var_mono_input_level(SS_XGDSPProgram *p) {
	p->coefficient_words[0x6d] = p->coefficient_words[0x6e] = (uint16_t)(p->insertion ? 0x100 : 0x200);
	xg_push_coefficients(p, LIST_MONO_INPUT, 2, 0);
}

void xg_var_mono_reset_state(SS_XGDSPProgram *p) {
	p->mono_x = p->mono_y = p->mono_shelf_y = 0;
	p->post_x = p->post_y = 0;
	p->peak_x2 = p->peak_y = p->peak_y2 = 0;
	p->post_shelf_y = 0;
	p->lfo_phase = 0;
}

/* ── Category-3 filter base ──────────────────────────────────────────────── */

const uint8_t XG_VAR_FILTER_UNWRITTEN[6] = { 0x7e, 0x7f, 0x8c, 0x8e, 0x99, 0x9b };

void xg_var_filter_push_hook(SS_XGDSPProgram *p, const uint8_t *list, int count, int offset) {
	if(!p->push_enabled) return;
	float *c = p->coefficients;
	for(int i = offset; i < offset + count; i++) {
		const int k = list[i];
		switch(k) {
			case 0x86: c[k] = (float)(c[k] * 0x1p-19); break;
			case 0x87: c[k] = (float)(c[k] * 8.0); break;
			case 0x7e:
				p->wah_step = (int)trunc((double)xg_raw_coefficient(p, 0x7e) * p->rate_inverse * 16777216.0);
				c[0xbf] = (float)(p->rate_inverse / 256.0);
				break;
			default: break;
		}
	}
}

/* ── Category-1 phaser base ──────────────────────────────────────────────── */

const uint8_t XG_VAR_PHASER_UNWRITTEN[24] = {
	0x79, 0x7a, 0x81, 0x88, 0x8b, 0x8c, 0x8f, 0x90, 0x93, 0x94, 0x97, 0x98,
	0x9b, 0x9c, 0xa8, 0xab, 0xac, 0xaf, 0xb0, 0xb3, 0xb4, 0xb7, 0xb8, 0xbb
};

void xg_var_phaser_push_hook(SS_XGDSPProgram *p, const uint8_t *list, int count, int offset) {
	if(!p->push_enabled) return;
	float *c = p->coefficients;
	for(int i = offset; i < offset + count; i++) {
		const int k = list[i];
		switch(k) {
			case 0x82: case 0x9d: c[k] = (float)(c[k] * 8.0); break;
			case 0x83: case 0x9e: c[k] = (float)(c[k] * 0x1p-19); break;
			case 0x79:
				p->sweep_step = (int)trunc((double)xg_raw_coefficient(p, 0x79) * p->rate_inverse * 4194304.0);
				break;
			case 0x9c:
				p->sweep_offset = (int)trunc((double)xg_raw_coefficient(p, 0x9c) * 4194304.0);
				break;
			default: break;
		}
	}
}