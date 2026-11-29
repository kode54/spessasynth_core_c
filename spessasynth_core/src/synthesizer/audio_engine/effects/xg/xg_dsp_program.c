/*
 * xg_dsp_program.c
 * The base for the XG DSP programs (S-YXG50 model). Port of upstream
 * effects/xg/implementation/dsp/xg_dsp_program.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <string.h>

#include "xg_dsp_program.h"
#include "xg_dsp_tables.h"

/* Address slots the original never stores. */
static bool skipped_address(int k) {
	return k == 0x0a || k == 0x0f || k == 0x14 || k == 0x1a;
}
static bool category_0_address(int k) {
	return k == 0x28 || k == 0x2d || k == 0x33 || k == 0x38 || k == 0x3a || k == 0x3b;
}

double xg_chop32(double value) {
	float f = (float)value;
	if(fabsf(f) > fabs(value))
		f = nextafterf(f, 0.0f);
	return f;
}
float xg_biased_round(double value) {
	return (float)(value >= 0 ? value + 0.5 : value - 0.5);
}
float xg_word_to_float(uint16_t word, int mode) {
	const int w = word & 0x3ff;
	if(mode == 2) {
		const int exponent = w >> 7;
		const int mantissa = w & 0x7f;
		return exponent == 7
			? (float)(mantissa / 128.0)
			: (float)((1 << exponent) * 2.384185791015625e-7 * mantissa);
	}
	const int signed_v = w > 0x200 ? w - 0x400 : w;
	return (float)(signed_v / (mode == 1 ? 128.0 : 512.0));
}
int xg_to_signed16(uint16_t value) {
	return (int16_t)value;
}
uint32_t xg_triangle(uint32_t u) {
	return u ^ ((u >> 22) ? XG_PHASE_MASK : 0);
}

void xg_program_init(SS_XGDSPProgram *p, double sample_rate, int max_buffer_size,
                     float *memory, size_t memory_length, int category) {
	memset(p, 0, sizeof(*p));
	p->sample_rate = sample_rate;
	p->max_buffer_size = max_buffer_size;
	p->category = category;
	p->address_scale = sample_rate / XG_DSP_SAMPLE_RATE;
	p->rate_ratio = (float)(sample_rate / XG_DSP_SAMPLE_RATE);
	p->rate_inverse = (float)(1.0 / p->rate_ratio);
	p->tick_length = (int)fmax(1.0, round(sample_rate * XG_CONTROL_TICK));
	p->memory = memory;
	p->mask = memory_length - 1;
	p->push_enabled = true;
	for(int i = 0; i < 16; i++) {
		p->ranges[i][0] = -1; /* default 0..127 */
		p->ranges[i][1] = 127;
	}
}

static int clamp_parameter(SS_XGDSPProgram *p, int param, int value) {
	int min = 0, max = 127;
	if(p->ranges[param][0] != -1) {
		min = p->ranges[param][0];
		max = p->ranges[param][1];
	}
	if(value < min) value = min;
	if(value > max) value = max;
	return value;
}

void xg_program_set_parameter(SS_XGDSPProgram *p, int param, int value) {
	if(param < 0 || param > 15) return;
	p->params[param] = (int16_t)clamp_parameter(p, param, value);
	if(p->convert) p->convert(p, param);
}

void xg_program_reset(SS_XGDSPProgram *p) {
	memset(p->memory, 0, (p->mask + 1) * sizeof(float));
	p->pointer = 0;
	if(p->reset_state) p->reset_state(p);

	memset(p->coefficient_words, 0, sizeof(p->coefficient_words));
	memset(p->address_words, 0, sizeof(p->address_words));
	memset(p->coefficients, 0, sizeof(p->coefficients));
	memset(p->taps, 0, sizeof(p->taps));
	for(size_t i = 0; i < p->coefficient_list_count; i++)
		p->coefficient_words[p->coefficient_list[i]] = p->words[i];
	for(size_t i = 0; i < p->address_list_count; i++)
		p->address_words[p->address_list[i]] = p->words[p->coefficient_list_count + i];
	for(int i = 0; i < 16; i++)
		p->params[i] = p->defaults[i];

	p->push_enabled = false;
	for(size_t i = 0; i < p->init_order_count; i++)
		if(p->convert) p->convert(p, p->init_order[i]);
	p->push_enabled = true;
	xg_push_addresses(p, p->address_list, (int)p->address_list_count, 0);
	xg_push_coefficients(p, p->coefficient_list, (int)p->coefficient_list_count, 0);
	for(int i = 0; i < 16; i++)
		xg_program_set_parameter(p, i, p->defaults[i]);
	p->input_level = 0;
	p->tick_counter = 0;
}

void xg_program_update_connection(SS_XGDSPProgram *p, bool is_insertion) {
	if(is_insertion == p->insertion) return;
	p->insertion = is_insertion;
	for(size_t i = 0; i < p->connection_parameters_count; i++)
		if(p->convert) p->convert(p, p->connection_parameters[i]);
}

void xg_push_coefficients(SS_XGDSPProgram *p, const uint8_t *list, int count, int offset) {
	float kept[32];
	if(p->unwritten_count)
		for(size_t i = 0; i < p->unwritten_count; i++) kept[i] = p->coefficients[p->unwritten[i]];
	if(p->push_enabled) {
		const int mode_offset = p->category * XG_COEFFICIENT_COUNT;
		for(int i = offset; i < offset + count; i++) {
			const int k = list[i];
			const int mode = XG_COEFFICIENT_MODES[mode_offset + k];
			if(mode != -1)
				p->coefficients[k] = xg_word_to_float(p->coefficient_words[k], mode);
		}
	}
	if(p->push_hook) p->push_hook(p, list, count, offset);
	if(p->unwritten_count)
		for(size_t i = 0; i < p->unwritten_count; i++) p->coefficients[p->unwritten[i]] = kept[i];
}

float xg_raw_coefficient(SS_XGDSPProgram *p, int index) {
	const int mode = XG_COEFFICIENT_MODES[p->category * XG_COEFFICIENT_COUNT + index];
	return mode == -1 ? 0 : xg_word_to_float(p->coefficient_words[index], mode);
}

void xg_push_addresses(SS_XGDSPProgram *p, const uint8_t *list, int count, int offset) {
	if(!p->push_enabled) return;
	for(int i = offset; i < offset + count; i++) {
		const int k = list[i];
		if(skipped_address(k)) continue;
		if(k >= 0x24 && k <= 0x3e) {
			const bool written = p->category == 0 ? category_0_address(k) : p->category >= 2;
			if(!written) continue;
		}
		p->taps[k] = (int32_t)trunc((double)p->address_words[k] * p->address_scale);
	}
}

int xg_mix_index(SS_XGDSPProgram *p) {
	return p->insertion ? p->params[9] : 127;
}
uint16_t xg_feedback_word(int level) {
	return (uint16_t)((((level - 0x40) * 0x7d) >> 4) & 0x3ff);
}
uint16_t xg_phase_word(int value) {
	return (uint16_t)((int)trunc(((0x40 - value) * 0x200) / 0x3c) & 0x3ff);
}
uint16_t xg_to_address_10us(int value) {
	return (uint16_t)(((value & 0xffff) * 0x70e5) >> 16);
}
uint16_t xg_to_address_100us(int value) {
	return (uint16_t)(((value & 0xffff) * 0x468f) >> 12);
}
int xg_signed_address(SS_XGDSPProgram *p, int index) {
	return xg_to_signed16(p->address_words[index]);
}

void xg_advance_fade(SS_XGDSPProgram *p, int sample_count, float target) {
	if(p->input_level >= target) {
		p->input_level = target;
		return;
	}
	p->tick_counter += sample_count;
	while(p->tick_counter >= p->tick_length && p->input_level < target) {
		p->tick_counter -= p->tick_length;
		p->input_level = fminf(target, p->input_level + XG_FADE_STEP);
	}
}

void xg_density_allpasses(SS_XGDSPProgram *p, int density, int diffusion, int row,
                          int doubled, const uint8_t *coefficient_list,
                          const uint8_t *address_list) {
	int bits = XG_DENSITY_MASK[density < 3 ? density : 3];
	const int start = row * 8;
	uint16_t *a = p->address_words;
	uint16_t *w = p->coefficient_words;
	for(int line = 0; line < 4; line++) {
		const int length_index = (line == 3 && diffusion == 0)
			? start + line * 2 - 2 : start + line * 2;
		int length = xg_to_signed16(xg_to_address_10us(XG_DENSITY_TABLE[length_index]));
		if(length == 0) length = 1;
		a[address_list[line * 2 + 1]] = (uint16_t)(length + xg_signed_address(p, address_list[line * 2]));

		int u6 = XG_DENSITY_TABLE[start + line * 2 + 1];
		int c0, c1, c2;
		if((bits & 1) == 0) {
			c0 = 0x80; c1 = 0; c2 = 0; u6 = 0;
		} else {
			c0 = (-xg_to_signed16((uint16_t)u6) >> 2) & 0xffff;
			c1 = (0x80 - c0) & 0xffff;
			c2 = (0x200 - u6) & 0xffff;
		}
		if(doubled & 1) {
			c0 = (c0 << 1) & 0xffff;
			c1 = (c1 << 1) & 0xffff;
		}
		bits >>= 1;
		doubled >>= 1;
		const int k = line * 4;
		w[coefficient_list[k]] = (uint16_t)(c0 & 0x3ff);
		w[coefficient_list[k + 1]] = (uint16_t)(c1 & 0x3ff);
		w[coefficient_list[k + 2]] = (uint16_t)(c2 & 0x3ff);
		w[coefficient_list[k + 3]] = (uint16_t)(u6 & 0x3ff);
	}
}

void xg_equalize_stereo(SS_XGDSPProgram *p, const float *input_left, const float *input_right,
                        float *output_left, float *output_right, int sample_count,
                        double gain, const uint8_t *list, double *state) {
	const float *c = p->coefficients;
	const double lb1L = c[list[0]], lb0L = c[list[1]], la1L = c[list[2]];
	const double hb1L = c[list[3]], hb0L = c[list[4]], ha1L = c[list[5]];
	const double lb1R = c[list[6]], lb0R = c[list[7]], la1R = c[list[8]];
	const double hb1R = c[list[9]], hb0R = c[list[10]], ha1R = c[list[11]];
	double lowXL = state[0], lowYL = state[1], highYL = state[2];
	double lowXR = state[3], lowYR = state[4], highYR = state[5];
	for(int i = 0; i < sample_count; i++) {
		double x = input_left[i] * gain;
		double low = lb1L * lowXL + lb0L * x + la1L * lowYL;
		highYL = low * hb0L + hb1L * lowYL + ha1L * highYL;
		lowXL = x; lowYL = low;
		output_left[i] = (float)highYL;
		x = input_right[i] * gain;
		low = lb1R * lowXR + lb0R * x + la1R * lowYR;
		highYR = low * hb0R + hb1R * lowYR + ha1R * highYR;
		lowXR = x; lowYR = low;
		output_right[i] = (float)highYR;
	}
	state[0] = lowXL; state[1] = lowYL; state[2] = highYL;
	state[3] = lowXR; state[4] = lowYR; state[5] = highYR;
}

/* ── Filter designer ─────────────────────────────────────────────────────── */

static double xg_prewarp(SS_XGDSPProgram *p, int frequency) {
	const double hz = fmin(XG_FILTER_FREQUENCIES[frequency & 0xff], p->sample_rate * 0.49);
	return (float)tan((M_PI * hz) / p->sample_rate);
}

static void first_order_coefficients(SS_XGDSPProgram *p, XGFilterShape shape, double w, int g) {
	double b0 = 0, b1 = 0, a1 = 0;
	switch(shape) {
		case XG_FILTER_LOWPASS:
		case XG_FILTER_HIGHPASS: {
			const double den = (float)(w + 1);
			if(shape == XG_FILTER_HIGHPASS) {
				b0 = (float)(XG_FILTER_GAIN_TBL[g] / den);
				b1 = -b0;
			} else {
				b0 = (float)((float)(XG_FILTER_GAIN_TBL[g] * w) / den);
				b1 = b0;
			}
			a1 = (float)((float)(1 - w) / den);
			break;
		}
		case XG_FILTER_LOWSHELF:
		case XG_FILTER_LOWSHELF_BOOSTED: {
			const double zero = g < 0x40 ? w : (float)(w * XG_FILTER_GAIN_TBL[g]);
			const double pole = g < 0x40 ? (float)(w * XG_FILTER_CUT[g]) : w;
			const double den = (float)(pole + 1);
			b0 = (float)((float)(zero + 1) / den);
			b1 = (float)((float)(zero - 1) / den);
			a1 = (float)((float)(1 - pole) / den);
			if(shape == XG_FILTER_LOWSHELF_BOOSTED) {
				b0 = (float)(b0 * XG_BOOST);
				b1 = (float)(b1 * XG_BOOST);
			}
			break;
		}
		case XG_FILTER_GAIN:
			b0 = XG_FILTER_GAIN_TBL[g]; b1 = 0; a1 = 0;
			break;
		case XG_FILTER_HIGHSHELF: {
			const double zero = g < 0x40 ? 1 : XG_FILTER_GAIN_TBL[g];
			const double pole = g < 0x40 ? XG_FILTER_CUT[g] : 1;
			const double den = (float)(pole + w);
			b0 = (float)((float)(zero + w) / den);
			b1 = (float)((float)(w - zero) / den);
			a1 = (float)((float)(pole - w) / den);
			break;
		}
		default:
			break;
	}
	p->first_order[0] = b0;
	p->first_order[1] = b1;
	p->first_order[2] = a1;
}

void xg_design_first_order(SS_XGDSPProgram *p, XGFilterShape shape, int frequency,
                           int gain_index, const uint8_t *list, int offset) {
	first_order_coefficients(p, shape, xg_prewarp(p, frequency), gain_index & 0x7f);
	const double b0 = p->first_order[0], b1 = p->first_order[1], a1 = p->first_order[2];

	const double e0 = (float)(b0 * 128);
	const double e1 = (float)(b1 * 128);
	double r0 = xg_biased_round(e0);
	double r1 = xg_biased_round(e1);
	const double err0 = trunc(r0) - e0;
	const double err1 = trunc(r1) - e1;
	const double sum = err0 + err1;
	if(sum >= -0.5) {
		if(sum > 0.5) {
			if(err0 <= err1) r1--; else r0--;
		}
	} else if(err0 > err1) r1++;
	else r0++;
	const double a = xg_biased_round((float)(a1 * 512));

	p->coefficient_words[list[offset]] = (uint16_t)((int)trunc(r0) & 0x3ff);
	p->coefficient_words[list[offset + 1]] = (uint16_t)((int)trunc(r1) & 0x3ff);
	p->coefficient_words[list[offset + 2]] = (uint16_t)((int)trunc(a) & 0x3ff);
	xg_push_coefficients(p, list, 3, offset);
}

static void push_second_order(SS_XGDSPProgram *p, double b0, double b1, double b2,
                              double a1, double a2, const uint8_t *list) {
	const double x0 = (float)(b0 * 128), x1 = (float)(b1 * 128), x2 = (float)(b2 * 128);
	const double x3 = (float)(a1 * 128), x4 = (float)(a2 * 128);
	double r0 = xg_biased_round(x0), r1 = xg_biased_round(x1), r2 = xg_biased_round(x2);
	double r3 = xg_biased_round(x3), r4 = xg_biased_round(x4);
	const double e0 = trunc(r0) - x0, e1 = trunc(r1) - x1, e2 = trunc(r2) - x2;
	const double e3 = trunc(r3) - x3, e4 = trunc(r4) - x4;
	const double sum = e1 + e0 + e2;
	if(sum >= -0.5) {
		if(sum > 0.5) {
			if(e1 <= e2) {
				if(e0 <= e2) r2--; else r0--;
			} else if(e0 <= e1) r1--;
			else r0--;
		}
	} else if(e1 > e2) {
		if(e0 > e2) r2++; else r0++;
	} else if(e0 > e1) r1++;
	else r0++;
	const double poles = e3 + e4;
	if(poles >= -0.5) {
		if(poles > 0.5) {
			if(e3 <= e4) r4--; else r3--;
		}
	} else if(e3 > e4) r4++;
	else r3++;
	uint16_t *w = p->coefficient_words;
	w[list[0]] = (uint16_t)((int)trunc(r0) & 0x3ff);
	w[list[1]] = (uint16_t)((int)trunc(r1) & 0x3ff);
	w[list[2]] = (uint16_t)((int)trunc(r2) & 0x3ff);
	w[list[3]] = (uint16_t)((int)trunc(r3) & 0x3ff);
	w[list[4]] = (uint16_t)((int)trunc(r4) & 0x3ff);
	xg_push_coefficients(p, list, 5, 0);
}

void xg_design_second_order(SS_XGDSPProgram *p, XGFilterShape shape, int frequency,
                            int gain_index, int width, const uint8_t *list) {
	const double w = xg_prewarp(p, frequency);
	const int g = gain_index & 0x7f;
	if(shape != XG_FILTER_PEAKING) {
		first_order_coefficients(p, shape, w, g);
		push_second_order(p, p->first_order[0], p->first_order[1], 0, p->first_order[2], 0, list);
		return;
	}
	const double w2 = (float)(w * w);
	double q = (float)((float)(w * 10) / (width & 0xff));
	double den, b0, b2;
	if(g < 0x40) {
		den = (float)((float)(w2 + (float)(q * XG_FILTER_CUT[g])) + 1);
		b0 = (float)((float)((float)(w2 + q) + 1) / den);
		b2 = (float)((float)((float)(1 - q) + w2) / den);
		q = (float)(q * XG_FILTER_CUT[g]);
	} else {
		const double zero = (float)(q * XG_FILTER_GAIN_TBL[g]);
		den = (float)((float)(w2 + q) + 1);
		b0 = (float)((float)((float)(w2 + zero) + 1) / den);
		b2 = (float)((float)((float)(1 - zero) + w2) / den);
	}
	const double b1 = (float)((float)((float)(w2 + w2) - 2) / den);
	const double a1 = -b1;
	const double a2 = (float)((float)((float)(q - 1) - w2) / den);
	push_second_order(p, b0, b1, b2, a1, a2, list);
}