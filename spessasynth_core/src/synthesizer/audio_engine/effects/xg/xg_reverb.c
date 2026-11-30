/*
 * xg_reverb.c
 * The S-YXG50 reverb program shared by all reverb block types. Port of
 * upstream effects/xg/implementation/dsp/reverb/xg_reverb.ts (XGReverb +
 * XGRoomReverb). Flow: mono input -> HPF -> LPF -> input node with feedback ->
 * two diffusion allpasses -> four damped delay lines -> per-side tap sums with
 * early reflections -> output allpasses.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "xg_dsp_program.h"
#include "xg_dsp_tables.h"
#include "xg_reverb_tables.h"
#include "xg_reverb_presets.h"

#if __has_include(<spessasynth_core/xg_effect.h>)
#include <spessasynth_core/xg_effect.h>
#else
#include "spessasynth/synthesizer/dsp/xg_effect.h"
#endif

#define REV_MEMORY_SIZE 27187
#define CENTER_PAN 362.0
#define DEFAULT_RETURN ((float)(64.0 / 127.0))
#define INPUT_LEVEL 2.0
#define OUTPUT_GAIN (512.0 / CENTER_PAN)

static const uint8_t COEFFICIENT_LIST[] = {
	0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23, 0x24, 0x29, 0x2a,
	0x2b, 0x2c, 0x2d, 0x2e, 0x2f, 0x30, 0x31, 0x32, 0x33, 0x38, 0x39, 0x3a,
	0x3b, 0x45, 0x46, 0x47, 0x48, 0x51, 0x52, 0x53, 0x54, 0x59, 0x5a, 0x5b,
	0x5c, 0x5d, 0x5e, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67
};
static const uint8_t ADDRESS_LIST[] = {
	0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x0b, 0x0c, 0x0d,
	0x10, 0x11, 0x12, 0x15, 0x17, 0x18, 0x1c, 0x1d, 0x1e, 0x1f, 0x20, 0x21,
	0x22, 0x23, 0x3f
};
static const uint8_t LIST_HPF[] = { 0x2e, 0x2d, 0x2f };
static const uint8_t LIST_LPF[] = { 0x31, 0x30, 0x32 };
static const uint8_t LIST_DIFFUSION[] = {
	0x1f, 0x0c, 0x00, 0x04, 0x21, 0x1c, 0x01, 0x05,
	0x22, 0x1e, 0x02, 0x06, 0x23, 0x20, 0x03, 0x07
};
static const uint8_t LIST_TIME[] = {
	0x5b, 0x5a, 0x59, 0x5e, 0x5d, 0x5c, 0x64, 0x63, 0x62, 0x67, 0x66, 0x65
};
static const uint8_t LIST_DENSITY_ADDRESS[] = { 0x10, 0x0b, 0x15, 0x0d, 0x18, 0x12, 0x1d, 0x17 };
static const uint8_t LIST_DENSITY_COEFFICIENT[] = {
	0x2c, 0x2b, 0x2a, 0x29, 0x3b, 0x3a, 0x39, 0x38,
	0x48, 0x47, 0x46, 0x45, 0x54, 0x53, 0x52, 0x51
};
static const uint8_t LIST_DELAY[] = { 0x08, 0x3f };
static const uint8_t LIST_BALANCE[] = { 0x1b, 0x20, 0x1c, 0x1d, 0x1e, 0x1f, 0x21, 0x22, 0x23, 0x24 };
static const uint8_t LIST_FEEDBACK[] = { 0x33 };
static const uint8_t INIT_ORDER[] = { 0, 1, 2, 3, 4, 11, 12, 14 };
static const uint8_t CONNECTION_PARAMETERS[] = { 9 };

typedef struct {
	SS_XGEffectProcessor proc; /* block-facing vtable, must be first */
	SS_XGDSPProgram base;
	bool variation;
	const XGReverbPresetDef *preset;
	double x1, y1, y2;
	double z0, z1, z2, z3;
	double dry_gain, wet_gain;
} XGReverb;

#define REV_FROM_PROG(p) ((XGReverb *)((char *)(p) - offsetof(XGReverb, base)))

/* ── Converter helpers ───────────────────────────────────────────────────── */

static void write_damping(XGReverb *r, int index, const uint8_t *list, int offset) {
	r->base.coefficient_words[list[offset]] = XG_REV_DAMP_INPUT[index];
	const uint16_t feedback = index > 0xca ? 0xff : XG_REV_DAMP_FEEDBACK[index];
	r->base.coefficient_words[list[offset + 1]] = feedback;
	r->base.coefficient_words[list[offset + 2]] = feedback;
}

static void reverb_time(XGReverb *r) {
	const int base = XG_REV_TIME_TABLE[r->base.params[0]];
	const int gain = r->preset->gain;
	for(int line = 0; line < 4; line++) {
		const int index = (XG_REV_TIME_OFFSETS[gain * 4 + line] + base) & 0xff;
		write_damping(r, index, LIST_TIME, line * 3);
	}
}

static void diffusion(XGReverb *r) {
	const int scale = XG_REV_DIFFUSION_SCALE[r->base.params[1]];
	const int row = r->preset->gain * 8;
	uint16_t *a = r->base.address_words;
	for(int line = 0; line < 4; line++) {
		const int s3 = xg_to_signed16(xg_to_address_10us(XG_REV_DIFFUSION_TABLE[row + line * 2]));
		const int s4 = xg_to_signed16(xg_to_address_10us(XG_REV_DIFFUSION_TABLE[row + line * 2 + 1]));
		const int step = (XG_REV_DIFFUSION_STEP[line] * scale) >> 7;
		const int g = line * 4;
		int base = xg_signed_address(&r->base, LIST_DIFFUSION[g]);
		a[LIST_DIFFUSION[g + 1]] = (uint16_t)(base + s4);
		if((line & 1) == 0) {
			a[LIST_DIFFUSION[g + 2]] = (uint16_t)(base + s3);
			base += step;
		} else {
			a[LIST_DIFFUSION[g + 2]] = (uint16_t)(base + step + s3);
		}
		a[LIST_DIFFUSION[g + 3]] = (uint16_t)(base + s3);
	}
}

static void density(XGReverb *r) {
	xg_density_allpasses(&r->base, r->base.params[11], r->base.params[1],
	                     r->preset->gain, 0xc, LIST_DENSITY_COEFFICIENT, LIST_DENSITY_ADDRESS);
}

static void output(XGReverb *r) {
	float a, b, c, d;
	if(r->base.params[11] == 0) {
		a = 0.5f; b = 0.5f; c = 0; d = 0;
	} else {
		const int row = r->preset->gain * 8;
		a = (float)(-(XG_DENSITY_TABLE[row + 5] / 1024.0));
		b = (float)(-(XG_DENSITY_TABLE[row + 7] / 1024.0));
		c = (float)(0.5 - a);
		d = (float)(0.5 - b);
	}
	const float level = (float)(CENTER_PAN * DEFAULT_RETURN);
	uint16_t *w = r->base.coefficient_words;
	w[0x48] = (uint16_t)((int)truncf(level * a) & 0x3ff);
	w[0x54] = (uint16_t)((int)truncf(level * b) & 0x3ff);
	w[0x47] = (uint16_t)((int)truncf(level * c) & 0x3ff);
	w[0x53] = (uint16_t)((int)truncf(level * d) & 0x3ff);
}

static void delays(XGReverb *r) {
	const int early = xg_to_address_100us(XG_DELAY_TABLE[r->base.params[2]]) +
	                  xg_signed_address(&r->base, 0x11);
	r->base.address_words[0x3f] = (uint16_t)early;
	r->base.address_words[0x08] = (uint16_t)(xg_to_address_100us(XG_DELAY_TABLE[r->base.params[10]]) +
	                              xg_to_signed16((uint16_t)early));
	xg_push_addresses(&r->base, LIST_DELAY, 2, 0);
}

static void balance(XGReverb *r) {
	const int p = r->base.params[12];
	const int early = (XG_MIX_DRY[p] * r->preset->early_level) >> 8;
	const int reverb = XG_MIX_WET[p];
	uint16_t *w = r->base.coefficient_words;
	w[0x1b] = w[0x20] = (uint16_t)(early & 0xffff);
	for(int k = 0x1c; k <= 0x24; k++)
		if(k != 0x20) w[k] = (uint16_t)(reverb & 0xffff);
	xg_push_coefficients(&r->base, LIST_BALANCE, 10, 0);
}

/* ── Room-shaped reverb helpers ──────────────────────────────────────────── */

static int room_gain(XGReverb *r, int dimension) {
	return XG_REV_ROOM_GAIN[r->preset->room_select * 6 + dimension];
}
static int wall_dimension(XGReverb *r) {
	return r->preset->wall;
}
static int wall_size(XGReverb *r) {
	return r->base.params[5 + wall_dimension(r)] + r->base.params[8];
}

static void room_time(XGReverb *r, int dimension, int size, int offset) {
	const int time = r->base.params[0];
	const int gain = room_gain(r, dimension);
	const int time_offset = XG_REV_ROOM_TIME_OFFSET[size];
	const int extra = time_offset < 0x38 ? 0 : time_offset - 0x38;
	int base;
	if(gain < 0) {
		base = time == 0 ? 0
			: (int)((trunc(((XG_REV_TIME_TABLE[time] - XG_REV_TIME_TABLE[time - 1]) * gain) / 10.0) +
			         XG_REV_TIME_TABLE[time])) & 0xff;
	} else {
		base = (int)((trunc(((XG_REV_TIME_TABLE[time + 1] - XG_REV_TIME_TABLE[time]) * gain) / 10.0) +
		              XG_REV_TIME_TABLE[time])) & 0xff;
	}
	write_damping(r, (extra + base) & 0xff, LIST_TIME, offset);
}

static void room_diffusion(XGReverb *r, int step, int size, int offset) {
	const int length = xg_to_address_10us(XG_REV_ROOM_SIZE[size]) & 0xffff;
	uint16_t *a = r->base.address_words;
	const int base = xg_signed_address(&r->base, LIST_DIFFUSION[offset]);
	const int half = length >> 1;
	a[LIST_DIFFUSION[offset + 1]] = (uint16_t)(length + base);
	const int shift = (XG_REV_DIFFUSION_STEP[step] * XG_REV_DIFFUSION_SCALE[r->base.params[1]]) >> 7;
	if((step & 1) == 0) {
		a[LIST_DIFFUSION[offset + 2]] = (uint16_t)(half + base);
		a[LIST_DIFFUSION[offset + 3]] = (uint16_t)(base + shift + half);
	} else {
		a[LIST_DIFFUSION[offset + 2]] = (uint16_t)(shift + base + half);
		a[LIST_DIFFUSION[offset + 3]] = (uint16_t)(base + half);
	}
}

static void room_dimension(XGReverb *r, int dimension, int step, int size, int line) {
	room_time(r, dimension, size, line * 3);
	room_diffusion(r, step, size, line * 4);
	xg_push_addresses(&r->base, LIST_DIFFUSION, 3, line * 4 + 1);
	xg_push_coefficients(&r->base, LIST_TIME, 3, line * 3);
}

static void wall(XGReverb *r) {
	const int size = wall_size(r);
	room_time(r, wall_dimension(r), size, 9);
	room_diffusion(r, XG_REV_ROOM_STEP[r->preset->room_step + 2], size, 12);
	xg_push_addresses(&r->base, LIST_DIFFUSION, 3, 13);
	xg_push_coefficients(&r->base, LIST_TIME, 3, 9);
}

/* ── Converter ───────────────────────────────────────────────────────────── */

static void rev_convert(SS_XGDSPProgram *p, int param) {
	XGReverb *r = REV_FROM_PROG(p);
	const int16_t *pp = p->params;
	if(r->preset->room) {
		switch(param) {
			case 0:
				room_time(r, 0, pp[5], 0);
				room_time(r, 1, pp[6], 3);
				room_time(r, 2, pp[7], 6);
				room_time(r, wall_dimension(r), wall_size(r), 9);
				xg_push_coefficients(p, LIST_TIME, 12, 0);
				return;
			case 1:
				room_diffusion(r, 0, pp[5], 0);
				room_diffusion(r, XG_REV_ROOM_STEP[r->preset->room_step], pp[6], 4);
				room_diffusion(r, XG_REV_ROOM_STEP[r->preset->room_step + 1], pp[7], 8);
				room_diffusion(r, XG_REV_ROOM_STEP[r->preset->room_step + 2], wall_size(r), 12);
				for(int line = 0; line < 4; line++)
					xg_push_addresses(p, LIST_DIFFUSION, 2, line * 4 + 2);
				density(r);
				xg_push_addresses(p, LIST_DENSITY_ADDRESS, 1, 7);
				return;
			case 3:
				xg_design_first_order(p, XG_FILTER_HIGHPASS, pp[3], 0x40, LIST_HPF, 0);
				return;
			case 5:
				room_dimension(r, 0, 0, pp[5], 0);
				return;
			case 6:
				room_dimension(r, 1, XG_REV_ROOM_STEP[r->preset->room_step], pp[6], 1);
				if(r->preset->wall == 1) wall(r);
				return;
			case 7:
				room_dimension(r, 2, XG_REV_ROOM_STEP[r->preset->room_step + 1], pp[7], 2);
				if(r->preset->wall == 2) wall(r);
				return;
			case 8:
				wall(r);
				return;
			default:
				break; /* fall through to the standard converter */
		}
	}
	switch(param) {
		case 0:
			reverb_time(r);
			xg_push_coefficients(p, LIST_TIME, 12, 0);
			break;
		case 1:
			diffusion(r);
			for(int line = 0; line < 4; line++)
				xg_push_addresses(p, LIST_DIFFUSION, 2, line * 4 + 2);
			density(r);
			if(!r->variation) output(r);
			xg_push_addresses(p, LIST_DENSITY_ADDRESS, 1, 7);
			break;
		case 2:
		case 10:
			delays(r);
			break;
		case 3:
			xg_design_first_order(p, XG_FILTER_HIGHPASS, pp[3],
			                      r->variation ? 0x40 : 0x40 + r->preset->hpf_gain, LIST_HPF, 0);
			break;
		case 9:
			if(!r->variation) break;
			{
				const int mix = xg_mix_index(p);
				r->dry_gain = XG_MIX_DRY[mix] / 512.0;
				r->wet_gain = XG_MIX_WET[mix] / 512.0;
			}
			break;
		case 4:
			xg_design_first_order(p, XG_FILTER_LOWPASS, pp[4], 0x40, LIST_LPF, 0);
			break;
		case 11:
			density(r);
			if(!r->variation) output(r);
			xg_push_coefficients(p, LIST_DENSITY_COEFFICIENT, 16, 0);
			break;
		case 12:
			balance(r);
			break;
		case 14:
			p->coefficient_words[0x33] = xg_feedback_word(pp[14]);
			xg_push_coefficients(p, LIST_FEEDBACK, 1, 0);
			break;
		default:
			break;
	}
}

/* ── Process ─────────────────────────────────────────────────────────────── */

static void rev_process(SS_XGDSPProgram *p, const float *input_left, const float *input_right,
                        float *output_left, float *output_right, int sample_count, bool is_insertion) {
	XGReverb *r = REV_FROM_PROG(p);
	xg_program_update_connection(p, is_insertion);
	float *memory = p->memory;
	const size_t mask = p->mask;
	const float *c = p->coefficients;
	const int32_t *t = p->taps;

	const float hb1 = c[0x2d], hb0 = c[0x2e], ha1 = c[0x2f];
	const float lb1 = c[0x30], lb0 = c[0x31], la1 = c[0x32];
	const float feedback = c[0x33];
	const float d1a = c[0x29], d1b = c[0x2a], d1c = c[0x2b], d1d = c[0x2c];
	const float d2a = c[0x38], d2b = c[0x39], d2c = c[0x3a], d2d = c[0x3b];
	const float k0z = c[0x59], k0r = c[0x5a], k0i = c[0x5b];
	const float k1z = c[0x5c], k1r = c[0x5d], k1i = c[0x5e];
	const float k2z = c[0x62], k2r = c[0x63], k2i = c[0x64];
	const float k3z = c[0x65], k3r = c[0x66], k3i = c[0x67];
	const float erL = c[0x1b], revL = c[0x1c], oLa = c[0x45], oLb = c[0x46], oLc = c[0x47], oLd = c[0x48];
	const float erR = c[0x20], revR = c[0x21], oRa = c[0x51], oRb = c[0x52], oRc = c[0x53], oRd = c[0x54];

	const int32_t tNode = t[0x11], tNodeRead = t[0x08], tD1Write = t[0x10], tD1Read = t[0x0b];
	const int32_t tD2Write = t[0x15], tD2Read = t[0x0d];
	const int32_t tL0Read = t[0x0c], tL0Write = t[0x1f], tL1Read = t[0x1c], tL1Write = t[0x21];
	const int32_t tL2Read = t[0x1e], tL2Write = t[0x22], tL3Read = t[0x20], tL3Write = t[0x23];
	const int32_t tEarly = t[0x3f];
	const int32_t tL0 = t[0x00], tL1 = t[0x01], tL2 = t[0x02], tL3 = t[0x03];
	const int32_t tR0 = t[0x04], tR1 = t[0x05], tR2 = t[0x06], tR3 = t[0x07];
	const int32_t tOLWrite = t[0x18], tOLRead = t[0x12], tORWrite = t[0x1d], tORRead = t[0x17];

	const bool insertion = r->variation && is_insertion;
	const float input_gain = p->input_level *
		(r->variation ? (insertion ? 0.5f : (float)XG_STEREO_SEND_LEVEL) : (float)M_SQRT1_2);
	const float dry_gain = (float)(r->dry_gain * p->input_level);
	const float wet_gain = (float)(r->wet_gain *
		(r->variation ? (insertion ? 1.0 : XG_RETURN_GAIN) : OUTPUT_GAIN));

	int pointer = p->pointer;
	double x1 = r->x1, y1 = r->y1, y2 = r->y2;
	double z0 = r->z0, z1 = r->z1, z2 = r->z2, z3 = r->z3;

	for(int i = 0; i < sample_count; i++) {
		const double x = (input_left[i] + input_right[i]) * input_gain;
		const double h = hb1 * x1 + hb0 * x + ha1 * y1;
		const double l = lb1 * y1 + la1 * y2 + h * lb0;
		x1 = x; y1 = h; y2 = l;

		const size_t iNodeRead = (tNodeRead + pointer) & mask;
		const size_t iD1Read = (tD1Read + pointer) & mask;
		memory[(tNode + pointer) & mask] = memory[iNodeRead] * feedback + (float)l;
		memory[(tD1Write + pointer) & mask] = memory[iNodeRead] * d1b + memory[iD1Read] * d1a;
		float f = memory[iNodeRead] * d1d + memory[iD1Read] * d1c;
		const size_t iD2Read = (tD2Read + pointer) & mask;
		memory[(tD2Write + pointer) & mask] = f * d2b + memory[iD2Read] * d2a;
		f = f * d2d + memory[iD2Read] * d2c;

		size_t iRead = (tL0Read + pointer) & mask;
		memory[(tL0Write + pointer) & mask] = (float)(k0z * z0 + f * k0i + memory[iRead] * k0r);
		z0 = memory[iRead];
		iRead = (tL1Read + pointer) & mask;
		memory[(tL1Write + pointer) & mask] = (float)(k1z * z1 + f * k1i + memory[iRead] * k1r);
		z1 = memory[iRead];
		iRead = (tL2Read + pointer) & mask;
		memory[(tL2Write + pointer) & mask] = (float)(k2z * z2 + f * k2i + memory[iRead] * k2r);
		z2 = memory[iRead];
		iRead = (tL3Read + pointer) & mask;
		memory[(tL3Write + pointer) & mask] = (float)(k3z * z3 + f * k3i + memory[iRead] * k3r);
		z3 = memory[iRead];

		const size_t iEarly = (tEarly + pointer) & mask;
		float sum = memory[iEarly] * erL +
			(memory[(tL3 + pointer) & mask] + memory[(tL2 + pointer) & mask] +
			 memory[(tL1 + pointer) & mask] + memory[(tL0 + pointer) & mask]) * revL;
		size_t iAllpass = (tOLRead + pointer) & mask;
		memory[(tOLWrite + pointer) & mask] = sum * oLb + memory[iAllpass] * oLa;
		output_left[i] = (sum * oLd + memory[iAllpass] * oLc) * wet_gain + input_left[i] * dry_gain;

		sum = memory[iEarly] * erR +
			(memory[(tR2 + pointer) & mask] + memory[(tR1 + pointer) & mask] +
			 memory[(tR0 + pointer) & mask] + memory[(tR3 + pointer) & mask]) * revR;
		iAllpass = (tORRead + pointer) & mask;
		memory[(tORWrite + pointer) & mask] = sum * oRb + memory[iAllpass] * oRa;
		output_right[i] = (sum * oRd + memory[iAllpass] * oRc) * wet_gain + input_right[i] * dry_gain;

		pointer = (pointer - 1) & mask;
	}
	p->pointer = pointer;
	r->x1 = x1; r->y1 = y1; r->y2 = y2;
	r->z0 = z0; r->z1 = z1; r->z2 = z2; r->z3 = z3;
	xg_advance_fade(p, sample_count, r->variation ? (is_insertion ? 1.0f : (float)XG_VARIATION_INPUT_LEVEL) : (float)INPUT_LEVEL);
}

static void rev_reset_state(SS_XGDSPProgram *p) {
	XGReverb *r = REV_FROM_PROG(p);
	r->x1 = r->y1 = r->y2 = 0;
	r->z0 = r->z1 = r->z2 = r->z3 = 0;
}

/* ── Creation + block registration ───────────────────────────────────────── */

static SS_XGEffectProcessor *rev_create(const XGReverbPresetDef *preset, double sr,
                                        int max_buf, float *memory, bool variation) {
	XGReverb *r = (XGReverb *)calloc(1, sizeof(*r));
	if(!r) return NULL;
	size_t length = (size_t)ceil((REV_MEMORY_SIZE * sr) / XG_DSP_SAMPLE_RATE);
	size_t pow2 = 1;
	while(pow2 < length) pow2 <<= 1;
	xg_program_init(&r->base, sr, max_buf, memory, pow2, 0);
	r->variation = variation;
	r->preset = preset;
	r->wet_gain = 1;
	r->base.type = preset->type;
	r->base.words = preset->words;
	r->base.defaults = preset->defaults;
	r->base.coefficient_list = COEFFICIENT_LIST;
	r->base.coefficient_list_count = sizeof(COEFFICIENT_LIST);
	r->base.address_list = ADDRESS_LIST;
	r->base.address_list_count = sizeof(ADDRESS_LIST);
	r->base.init_order = INIT_ORDER;
	r->base.init_order_count = sizeof(INIT_ORDER);
	r->base.connection_parameters = CONNECTION_PARAMETERS;
	r->base.connection_parameters_count = sizeof(CONNECTION_PARAMETERS);
	r->base.ranges[0][0] = 0; r->base.ranges[0][1] = 69;
	r->base.ranges[1][0] = 0; r->base.ranges[1][1] = 10;
	r->base.ranges[2][0] = 0; r->base.ranges[2][1] = 63;
	r->base.ranges[3][0] = 0; r->base.ranges[3][1] = 52;
	r->base.ranges[4][0] = 34; r->base.ranges[4][1] = 60;
	r->base.ranges[5][0] = 0; r->base.ranges[5][1] = 37;
	r->base.ranges[6][0] = 0; r->base.ranges[6][1] = 73;
	r->base.ranges[7][0] = 0; r->base.ranges[7][1] = 104;
	r->base.ranges[8][0] = 0; r->base.ranges[8][1] = 30;
	r->base.ranges[10][0] = 0; r->base.ranges[10][1] = 63;
	r->base.convert = rev_convert;
	r->base.process = rev_process;
	r->base.reset_state = rev_reset_state;
	return &r->proc;
}

/* The XG effect processor vtable wraps the program (proc is the first member). */
static void rev_proc_reset(SS_XGEffectProcessor *self) {
	xg_program_reset(&((XGReverb *)self)->base);
}
static void rev_proc_set(SS_XGEffectProcessor *self, int param, int value) {
	xg_program_set_parameter(&((XGReverb *)self)->base, param, value);
}
static void rev_proc_process(SS_XGEffectProcessor *self, const float *iL, const float *iR,
                             float *oL, float *oR, int n, bool ins) {
	SS_XGDSPProgram *p = &((XGReverb *)self)->base;
	p->process(p, iL, iR, oL, oR, n, ins);
}
static void rev_proc_free(SS_XGEffectProcessor *self) { free(self); }

/* One create function per preset, generated into the effect map. */
#define REV_CREATE_FN(name, idx) \
	SS_XGEffectProcessor *name(double sr, int mb, float *mem, bool var) { \
		SS_XGEffectProcessor *p = rev_create(&XG_REVERB_PRESETS[idx], sr, mb, mem, var); \
		if(p) { p->reset = rev_proc_reset; p->set_parameter = rev_proc_set; \
		        p->process = rev_proc_process; p->free = rev_proc_free; \
		        xg_program_reset(&((XGReverb *)p)->base); } \
		return p; \
	}
REV_CREATE_FN(rev_hall1, 0)
REV_CREATE_FN(rev_hall2, 1)
REV_CREATE_FN(rev_hall_m, 2)
REV_CREATE_FN(rev_hall_l, 3)
REV_CREATE_FN(rev_room1, 4)
REV_CREATE_FN(rev_room2, 5)
REV_CREATE_FN(rev_room3, 6)
REV_CREATE_FN(rev_room_s, 7)
REV_CREATE_FN(rev_room_m, 8)
REV_CREATE_FN(rev_room_l, 9)
REV_CREATE_FN(rev_stage1, 10)
REV_CREATE_FN(rev_stage2, 11)
REV_CREATE_FN(rev_plate, 12)
REV_CREATE_FN(rev_gm_plate, 13)
REV_CREATE_FN(rev_white_room, 14)
REV_CREATE_FN(rev_tunnel, 15)
REV_CREATE_FN(rev_basement, 16)

static const SS_XGEffectEntry XG_REVERB_MAP[] = {
	{ 0x0100, rev_hall1, REV_MEMORY_SIZE },
	{ 0x0101, rev_hall2, REV_MEMORY_SIZE },
	{ 0x0106, rev_hall_m, REV_MEMORY_SIZE },
	{ 0x0107, rev_hall_l, REV_MEMORY_SIZE },
	{ 0x0200, rev_room1, REV_MEMORY_SIZE },
	{ 0x0201, rev_room2, REV_MEMORY_SIZE },
	{ 0x0202, rev_room3, REV_MEMORY_SIZE },
	{ 0x0205, rev_room_s, REV_MEMORY_SIZE },
	{ 0x0206, rev_room_m, REV_MEMORY_SIZE },
	{ 0x0207, rev_room_l, REV_MEMORY_SIZE },
	{ 0x0300, rev_stage1, REV_MEMORY_SIZE },
	{ 0x0301, rev_stage2, REV_MEMORY_SIZE },
	{ 0x0400, rev_plate, REV_MEMORY_SIZE },
	{ 0x0407, rev_gm_plate, REV_MEMORY_SIZE },
	{ 0x1000, rev_white_room, REV_MEMORY_SIZE },
	{ 0x1100, rev_tunnel, REV_MEMORY_SIZE },
	{ 0x1300, rev_basement, REV_MEMORY_SIZE },
};

SS_XGEffectBlock *ss_xg_reverb_block_new(double sample_rate, int max_buffer_size) {
	SS_XGEffectBlock *b = (SS_XGEffectBlock *)calloc(1, sizeof(*b));
	if(!b) return NULL;
	ss_xg_block_init(b, XG_REVERB_MAP, sizeof(XG_REVERB_MAP) / sizeof(XG_REVERB_MAP[0]),
	                 ss_xg_no_effect_create, 0x0100, sample_rate, max_buffer_size, false);
	return b;
}