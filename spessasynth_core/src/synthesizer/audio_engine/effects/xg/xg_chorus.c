/*
 * xg_chorus.c
 * The S-YXG50 chorus program shared by chorus, celeste and flanger block
 * types. Port of upstream effects/xg/implementation/dsp/chorus/xg_chorus.ts
 * (XGChorusBase + XGChorus/XGCeleste/XGFlanger). Flow: two-band input EQ per
 * side -> delay line(s) read by triangle-LFO-modulated taps with feedback.
 * Mono input mode feeds one line, the right tap a second LFO phase of it;
 * celeste adds a third modulated tap per side.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "xg_dsp_program.h"
#include "xg_dsp_tables.h"
#include "xg_chorus_presets.h"

#if __has_include(<spessasynth_core/xg_effect.h>)
#include <spessasynth_core/xg_effect.h>
#else
#include "spessasynth/synthesizer/dsp/xg_effect.h"
#endif

#define CHO_MEMORY_SIZE 32768
#define INPUT_LEVEL (103.0 / 32.0)
#define STEREO_BASE 4096
#define VARIATION_STEREO_BASE 16384

static const uint8_t COEFFICIENT_LIST[] = {
	0x09, 0x0a, 0x1a, 0x25, 0x28, 0x34, 0x37, 0x3c, 0x3d, 0x3e, 0x3f, 0x40,
	0x41, 0x42, 0x49, 0x4a, 0x4b, 0x4c, 0x4d, 0x4e, 0x4f, 0x50, 0x5f, 0x60,
	0x61, 0x68, 0x69, 0x6a
};
static const uint8_t ADDRESS_LIST[] = {
	0x09, 0x0a, 0x0e, 0x0f, 0x13, 0x14, 0x16, 0x19, 0x1a, 0x1b
};
static const uint8_t LIST_LOW_LEFT[] = { 0x4a, 0x49, 0x4b };
static const uint8_t LIST_LOW_RIGHT[] = { 0x3d, 0x3c, 0x3e };
static const uint8_t LIST_HIGH_LEFT[] = { 0x4d, 0x4c, 0x4e };
static const uint8_t LIST_HIGH_RIGHT[] = { 0x40, 0x3f, 0x41 };
static const uint8_t LIST_FEEDBACK[] = { 0x4f, 0x42 };
static const uint8_t LIST_DEPTH[] = { 0x1a, 0x28, 0x37 };
static const uint8_t LIST_LEFT_TAPS[] = { 0x09, 0x0a, 0x13, 0x14 };
static const uint8_t LIST_RIGHT_TAPS[] = { 0x16, 0x0e, 0x0f, 0x19, 0x1a };
static const uint8_t LIST_DRY_WET[] = { 0x5f, 0x60, 0x61, 0x68, 0x69, 0x6a };
static const uint8_t LIST_EQUALIZER[] = {
	0x49, 0x4a, 0x4b, 0x4c, 0x4d, 0x4e, 0x3c, 0x3d, 0x3e, 0x3f, 0x40, 0x41
};
static const uint8_t INIT_ORDER_CHORUS[] = { 0, 1, 2, 3 };
static const uint8_t INIT_ORDER_FLANGER[] = { 0, 1, 2, 3, 13 };
static const uint8_t CONNECTION_PARAMETERS[] = { 5, 9 };

typedef struct {
	SS_XGEffectProcessor proc; /* block-facing vtable, must be first */
	SS_XGDSPProgram base;
	bool variation;
	bool three_taps;
	int kind; /* 0 chorus, 1 celeste, 2 flanger */
	const XGChorusPresetDef *preset;
	/* LFO and tap modulation, updated every 4 samples. */
	uint32_t phase;
	int step, right_offset, third_offset;
	int depth_left, depth_right, depth_third;
	int lfo_counter;
	int int_left, int_right, int_third;
	double frac_left, frac_right, frac_third;
	float *input_left;
	float *input_right;
	double equalizer_state[6];
} XGChorus;

#define CHO_FROM_PROG(p) ((XGChorus *)((char *)(p) - offsetof(XGChorus, base)))

/* ── Converters ──────────────────────────────────────────────────────────── */

/* Derive the integer LFO parameters the DSP runs on. Installed as the program
 * push hook so it fires on every coefficient push (including the reset push),
 * mirroring upstream's virtual pushCoefficients override. */
static void cho_push_hook(SS_XGDSPProgram *p, const uint8_t *list, int count, int offset) {
	XGChorus *c = CHO_FROM_PROG(p);
	const double inverse = p->rate_inverse;
	const double depth_scale = (float)((double)p->rate_ratio * 2048.0);
	const float *co = p->coefficients;
	for(int i = offset; i < offset + count; i++) {
		switch(list[i]) {
			case 0x09: c->step = (int)trunc((double)co[0x09] * inverse * 16777216.0); break;
			case 0x25: c->right_offset = (int)trunc((double)co[0x25] * 4194304.0); break;
			case 0x34: c->third_offset = (int)trunc((double)co[0x34] * 4194304.0); break;
			case 0x1a: c->depth_left = (int)trunc((double)co[0x1a] * depth_scale); break;
			case 0x28: c->depth_right = (int)trunc((double)co[0x28] * depth_scale); break;
			case 0x37: c->depth_third = (int)trunc((double)co[0x37] * depth_scale); break;
			default: break;
		}
	}
}

static void cho_push(SS_XGDSPProgram *p, const uint8_t *list, int count, int offset) {
	xg_push_coefficients(p, list, count, offset);
}

static void cho_depth(SS_XGDSPProgram *p) {
	XGChorus *c = CHO_FROM_PROG(p);
	uint16_t *w = p->coefficient_words;
	if(c->kind == 2) {
		const int word = (p->params[1] * 0x80) / 0x7f;
		w[0x1a] = w[0x28] = (uint16_t)word;
		cho_push(p, LIST_DEPTH, 2, 0);
	} else {
		const int word = ((p->params[1] << 1) * 0x80) / 0x7f;
		for(int k = 0; k < 3; k++) w[LIST_DEPTH[k]] = (uint16_t)word;
		cho_push(p, LIST_DEPTH, 3, 0);
	}
}

static uint16_t cho_feedback(SS_XGDSPProgram *p) {
	XGChorus *c = CHO_FROM_PROG(p);
	if(c->kind == 2) return xg_feedback_word(p->params[2]);
	return (uint16_t)((((int32_t)(p->params[2] - 0x40) * 0x5e) >> 4) & 0x3ff);
}

static void cho_place_taps(SS_XGDSPProgram *p) {
	XGChorus *c = CHO_FROM_PROG(p);
	const int16_t *pp = p->params;
	uint16_t *a = p->address_words;
	const int delay = xg_to_signed16(xg_to_address_100us(XG_DELAY_OFFSET[pp[3]]));
	int base = xg_signed_address(p, 0x1b);
	a[0x09] = (uint16_t)(base + 1 + delay);
	a[0x0a] = (uint16_t)(base + 2 + delay);
	a[0x13] = (uint16_t)(base + 0x41 + delay);
	a[0x14] = (uint16_t)(base + 0x42 + delay);
	if(pp[14] == 1) {
		p->coefficient_words[0x50] = 0;
		base = c->variation ? VARIATION_STEREO_BASE : STEREO_BASE;
		a[0x16] = (uint16_t)base;
	} else {
		p->coefficient_words[0x50] = 0x200;
		a[0x16] = 0;
	}
	a[0x0e] = (uint16_t)(base + 1 + delay);
	a[0x0f] = (uint16_t)(base + 2 + delay);
	a[0x19] = (uint16_t)(base + 0x41 + delay);
	a[0x1a] = (uint16_t)(base + 0x42 + delay);
	const uint8_t cross[] = { 0x50 };
	cho_push(p, cross, 1, 0);
	xg_push_addresses(p, LIST_LEFT_TAPS, 4, 0);
	xg_push_addresses(p, LIST_RIGHT_TAPS, 5, 0);
}

static void cho_convert(SS_XGDSPProgram *p, int param) {
	XGChorus *c = CHO_FROM_PROG(p);
	const int16_t *pp = p->params;
	uint16_t *w = p->coefficient_words;
	if(c->kind == 2 && param == 13) {
		w[0x25] = xg_phase_word(pp[13]);
		const uint8_t l[] = { 0x25 };
		cho_push(p, l, 1, 0);
		return;
	}
	switch(param) {
		case 0: {
			w[0x09] = XG_LFO_RATE[pp[0]];
			const uint8_t l[] = { 0x09 };
			cho_push(p, l, 1, 0);
			break;
		}
		case 1:
			cho_depth(p);
			break;
		case 2:
			w[0x42] = w[0x4f] = cho_feedback(p);
			cho_push(p, LIST_FEEDBACK, 2, 0);
			break;
		case 3:
		case 14:
			cho_place_taps(p);
			cho_convert(p, 5);
			cho_convert(p, 7);
			cho_convert(p, 9);
			break;
		case 5:
		case 6: {
			/* The variation drops the +3 dB low shelf in mono insertion mode. */
			const XGFilterShape shape =
				(c->variation && p->insertion && pp[14] != 1)
					? XG_FILTER_LOWSHELF : XG_FILTER_LOWSHELF_BOOSTED;
			xg_design_first_order(p, shape, pp[5], pp[6], LIST_LOW_LEFT, 0);
			xg_design_first_order(p, shape, pp[5], pp[6], LIST_LOW_RIGHT, 0);
			break;
		}
		case 7:
		case 8:
			xg_design_first_order(p, XG_FILTER_HIGHSHELF, pp[7], pp[8], LIST_HIGH_LEFT, 0);
			xg_design_first_order(p, XG_FILTER_HIGHSHELF, pp[7], pp[8], LIST_HIGH_RIGHT, 0);
			break;
		case 9: {
			/* Dry/wet only in the variation; system mode is always fully wet. */
			if(!c->variation) break;
			const int mix = xg_mix_index(p);
			const bool stereo = pp[14] == 1;
			int dry = XG_PAN_LEFT[mix];
			if(stereo) dry = (dry * 7) / 10;
			int wet = XG_PAN_RIGHT[mix];
			if(!stereo && p->insertion) wet = (wet * 7) / 10;
			wet = (c->preset->variation_gain * wet) >> 6;
			w[0x5f] = w[0x68] = (uint16_t)(dry & 0x3ff);
			w[0x60] = w[0x69] = w[0x61] = w[0x6a] = (uint16_t)(wet & 0x3ff);
			cho_push(p, LIST_DRY_WET, 6, 0);
			break;
		}
		default:
			break;
	}
}

/* ── Process ─────────────────────────────────────────────────────────────── */

static void cho_process(SS_XGDSPProgram *p, const float *input_left, const float *input_right,
                        float *output_left, float *output_right, int sample_count, bool is_insertion) {
	XGChorus *c = CHO_FROM_PROG(p);
	xg_program_update_connection(p, is_insertion);
	float *memory = p->memory;
	const size_t mask = p->mask;
	const float *co = p->coefficients;
	const int32_t *t = p->taps;

	const double feedbackL = co[0x4f], feedbackR = co[0x42], rightToLeft = co[0x50];
	const double outL = co[0x60], outR = co[0x69], outThirdL = co[0x61], outThirdR = co[0x6a];
	const double dryL = co[0x5f], dryR = co[0x68];
	const double output_gain = (is_insertion && c->variation) ? 1.0 : (double)XG_RETURN_GAIN;
	const int32_t tReadL = t[0x09], tReadR = t[0x0e], tThirdL = t[0x13], tThirdR = t[0x19];
	const int32_t tWriteL = t[0x1b], tWriteR = t[0x16];
	const bool three_taps = c->three_taps;

	float *eqL = c->input_left;
	float *eqR = c->input_right;
	xg_equalize_stereo(p, input_left, input_right, eqL, eqR, sample_count,
	                   p->input_level * ((is_insertion && c->variation) ? 1.0f : (float)XG_STEREO_SEND_LEVEL),
	                   LIST_EQUALIZER, c->equalizer_state);

	int pointer = p->pointer;
	uint32_t phase = c->phase;
	int lfo_counter = c->lfo_counter;
	int int_left = c->int_left, int_right = c->int_right, int_third = c->int_third;
	double frac_left = c->frac_left, frac_right = c->frac_right, frac_third = c->frac_third;
	const int step = c->step, right_offset = c->right_offset, third_offset = c->third_offset;
	const int depth_left = c->depth_left, depth_right = c->depth_right, depth_third = c->depth_third;

	for(int i = 0; i < sample_count; i++) {
		const double inL = eqL[i];
		const double inR = eqR[i];

		if((lfo_counter++ & 3) == 0) {
			phase = (phase + (uint32_t)step) & XG_PHASE_MASK;
			double v = (double)xg_triangle(phase) * depth_left;
			int_left = (int)floor(v * XG_TRIANGLE_SCALE);
			frac_left = fmod(v, XG_TRIANGLE_PEAK) * XG_TRIANGLE_SCALE;
			v = (double)xg_triangle((phase - (uint32_t)right_offset) & XG_PHASE_MASK) * depth_right;
			int_right = (int)floor(v * XG_TRIANGLE_SCALE);
			frac_right = fmod(v, XG_TRIANGLE_PEAK) * XG_TRIANGLE_SCALE;
			if(three_taps) {
				v = (double)xg_triangle((phase - (uint32_t)third_offset) & XG_PHASE_MASK) * depth_third;
				int_third = (int)floor(v * XG_TRIANGLE_SCALE);
				frac_third = fmod(v, XG_TRIANGLE_PEAK) * XG_TRIANGLE_SCALE;
			}
		}

		size_t k = (size_t)(tReadL + pointer + int_left) & mask;
		const double tapL = ((double)memory[(k + 1) & mask] - memory[k]) * frac_left + memory[k];
		k = (size_t)(tReadR + pointer + int_right) & mask;
		const double tapR = ((double)memory[(k + 1) & mask] - memory[k]) * frac_right + memory[k];
		double wetL = tapL * outL;
		double wetR = tapR * outR;
		if(three_taps) {
			k = (size_t)(tThirdL + pointer + int_third) & mask;
			wetL += (((double)memory[(k + 1) & mask] - memory[k]) * frac_third + memory[k]) * outThirdL;
			k = (size_t)(tThirdR + pointer + int_third) & mask;
			wetR += (((double)memory[(k + 1) & mask] - memory[k]) * frac_third + memory[k]) * outThirdR;
		}
		memory[(tWriteL + pointer) & mask] = (float)(rightToLeft * inR + tapL * feedbackL + inL);
		memory[(tWriteR + pointer) & mask] = (float)(tapR * feedbackR + inR);
		output_left[i] = (float)((wetL + inL * dryL) * output_gain);
		output_right[i] = (float)((wetR + inR * dryR) * output_gain);

		pointer = (pointer - 1) & (int)mask;
	}
	p->pointer = pointer;
	c->phase = phase;
	c->lfo_counter = lfo_counter & 3;
	c->int_left = int_left; c->frac_left = frac_left;
	c->int_right = int_right; c->frac_right = frac_right;
	c->int_third = int_third; c->frac_third = frac_third;
	xg_advance_fade(p, sample_count,
	                c->variation ? (is_insertion ? 1.0f : (float)XG_VARIATION_INPUT_LEVEL) : (float)INPUT_LEVEL);
}

static void cho_reset_state(SS_XGDSPProgram *p) {
	XGChorus *c = CHO_FROM_PROG(p);
	c->phase = 0;
	c->lfo_counter = 0;
	c->int_left = c->int_right = c->int_third = 0;
	c->frac_left = c->frac_right = c->frac_third = 0;
	memset(c->equalizer_state, 0, sizeof(c->equalizer_state));
}

/* ── Creation + block registration ───────────────────────────────────────── */

static SS_XGEffectProcessor *cho_create(const XGChorusPresetDef *preset, double sr,
                                        int max_buf, float *memory, bool variation) {
	XGChorus *c = (XGChorus *)calloc(1, sizeof(*c));
	if(!c) return NULL;
	size_t length = (size_t)ceil((CHO_MEMORY_SIZE * sr) / XG_DSP_SAMPLE_RATE);
	size_t pow2 = 1;
	while(pow2 < length) pow2 <<= 1;
	xg_program_init(&c->base, sr, max_buf, memory, pow2, 0);
	c->variation = variation;
	c->preset = preset;
	c->kind = preset->kind;
	c->three_taps = preset->kind == 1;
	c->input_left = (float *)calloc(max_buf, sizeof(float));
	c->input_right = (float *)calloc(max_buf, sizeof(float));
	c->base.type = preset->type;
	c->base.words = preset->words;
	c->base.defaults = preset->defaults;
	c->base.coefficient_list = COEFFICIENT_LIST;
	c->base.coefficient_list_count = sizeof(COEFFICIENT_LIST);
	c->base.address_list = ADDRESS_LIST;
	c->base.address_list_count = sizeof(ADDRESS_LIST);
	c->base.init_order = preset->kind == 2 ? INIT_ORDER_FLANGER : INIT_ORDER_CHORUS;
	c->base.init_order_count = preset->kind == 2 ? sizeof(INIT_ORDER_FLANGER) : sizeof(INIT_ORDER_CHORUS);
	c->base.connection_parameters = CONNECTION_PARAMETERS;
	c->base.connection_parameters_count = sizeof(CONNECTION_PARAMETERS);
	/* PARAMETER_RANGES; the rest default to 0..127. */
	c->base.ranges[2][0] = 1; c->base.ranges[2][1] = 127;
	c->base.ranges[5][0] = 8; c->base.ranges[5][1] = 40;
	c->base.ranges[6][0] = 52; c->base.ranges[6][1] = 76;
	c->base.ranges[7][0] = 28; c->base.ranges[7][1] = 58;
	c->base.ranges[8][0] = 52; c->base.ranges[8][1] = 76;
	c->base.ranges[14][0] = 0; c->base.ranges[14][1] = 1;
	if(preset->kind == 2) { /* FLANGER_RANGES */
		c->base.ranges[3][0] = 0; c->base.ranges[3][1] = 63;
		c->base.ranges[13][0] = 4; c->base.ranges[13][1] = 124;
	}
	c->base.convert = cho_convert;
	c->base.process = cho_process;
	c->base.reset_state = cho_reset_state;
	c->base.push_hook = cho_push_hook;
	return &c->proc;
}

static void cho_proc_reset(SS_XGEffectProcessor *self) {
	xg_program_reset(&((XGChorus *)self)->base);
}
static void cho_proc_set(SS_XGEffectProcessor *self, int param, int value) {
	XGChorus *c = (XGChorus *)self;
	/* A flanger's input mode is fixed per type. */
	if(c->kind == 2 && param == 14) return;
	xg_program_set_parameter(&c->base, param, value);
}
static void cho_proc_process(SS_XGEffectProcessor *self, const float *iL, const float *iR,
                             float *oL, float *oR, int n, bool ins) {
	SS_XGDSPProgram *p = &((XGChorus *)self)->base;
	p->process(p, iL, iR, oL, oR, n, ins);
}
static void cho_proc_free(SS_XGEffectProcessor *self) {
	XGChorus *c = (XGChorus *)self;
	free(c->input_left);
	free(c->input_right);
	free(c);
}

#define CHO_CREATE_FN(name, idx) \
	SS_XGEffectProcessor *name(double sr, int mb, float *mem, bool var) { \
		SS_XGEffectProcessor *p = cho_create(&XG_CHORUS_PRESETS[idx], sr, mb, mem, var); \
		if(p) { p->reset = cho_proc_reset; p->set_parameter = cho_proc_set; \
		        p->process = cho_proc_process; p->free = cho_proc_free; \
		        xg_program_reset(&((XGChorus *)p)->base); } \
		return p; \
	}
CHO_CREATE_FN(cho_chorus1, 0)
CHO_CREATE_FN(cho_chorus2, 1)
CHO_CREATE_FN(cho_chorus3, 2)
CHO_CREATE_FN(cho_gm_chorus1, 3)
CHO_CREATE_FN(cho_gm_chorus2, 4)
CHO_CREATE_FN(cho_gm_chorus3, 5)
CHO_CREATE_FN(cho_gm_chorus4, 6)
CHO_CREATE_FN(cho_fb_chorus, 7)
CHO_CREATE_FN(cho_chorus4, 8)
CHO_CREATE_FN(cho_celeste1, 9)
CHO_CREATE_FN(cho_celeste2, 10)
CHO_CREATE_FN(cho_celeste3, 11)
CHO_CREATE_FN(cho_celeste4, 12)
CHO_CREATE_FN(cho_flanger1, 13)
CHO_CREATE_FN(cho_flanger2, 14)
CHO_CREATE_FN(cho_gm_flanger, 15)
CHO_CREATE_FN(cho_flanger3, 16)

static const SS_XGEffectEntry XG_CHORUS_MAP[] = {
	{ 0x4100, cho_chorus1, CHO_MEMORY_SIZE },
	{ 0x4101, cho_chorus2, CHO_MEMORY_SIZE },
	{ 0x4102, cho_chorus3, CHO_MEMORY_SIZE },
	{ 0x4103, cho_gm_chorus1, CHO_MEMORY_SIZE },
	{ 0x4104, cho_gm_chorus2, CHO_MEMORY_SIZE },
	{ 0x4105, cho_gm_chorus3, CHO_MEMORY_SIZE },
	{ 0x4106, cho_gm_chorus4, CHO_MEMORY_SIZE },
	{ 0x4107, cho_fb_chorus, CHO_MEMORY_SIZE },
	{ 0x4108, cho_chorus4, CHO_MEMORY_SIZE },
	{ 0x4200, cho_celeste1, CHO_MEMORY_SIZE },
	{ 0x4201, cho_celeste2, CHO_MEMORY_SIZE },
	{ 0x4202, cho_celeste3, CHO_MEMORY_SIZE },
	{ 0x4208, cho_celeste4, CHO_MEMORY_SIZE },
	{ 0x4300, cho_flanger1, CHO_MEMORY_SIZE },
	{ 0x4301, cho_flanger2, CHO_MEMORY_SIZE },
	{ 0x4307, cho_gm_flanger, CHO_MEMORY_SIZE },
	{ 0x4308, cho_flanger3, CHO_MEMORY_SIZE },
};

SS_XGEffectBlock *ss_xg_chorus_block_new(double sample_rate, int max_buffer_size) {
	SS_XGEffectBlock *b = (SS_XGEffectBlock *)calloc(1, sizeof(*b));
	if(!b) return NULL;
	ss_xg_block_init(b, XG_CHORUS_MAP, sizeof(XG_CHORUS_MAP) / sizeof(XG_CHORUS_MAP[0]),
	                 ss_xg_no_effect_create, 0x4100, sample_rate, max_buffer_size, false);
	return b;
}