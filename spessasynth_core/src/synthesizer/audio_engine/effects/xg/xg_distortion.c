/*
 * xg_distortion.c
 * The S-YXG50 distortion program shared by DISTORTION, OVER DRIVE and AMP
 * SIMULATOR. Port of upstream dsp/distortion/*.ts. The band-limited mono input
 * drives six gain-and-clip stages whose weighted sum is the waveshaped signal;
 * a low pass, mid peaking EQ and low shelf (the amp cabinet) follow.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "xg_variation_program.h"
#include "xg_dsp_tables.h"
#include "xg_dist_tables.h"
#include "xg_dist_presets.h"

#if __has_include(<spessasynth_core/xg_effect.h>)
#include <spessasynth_core/xg_effect.h>
#else
#include "spessasynth/synthesizer/dsp/xg_effect.h"
#endif

#define CLIP_HIGH (131071.0 / 32768.0)
#define CLIP_LOW (-4.0)
#define VARIATION_GAIN 63

static const uint8_t LIST_LOW_A[] = { 0x70, 0x6f, 0x71 };
static const uint8_t LIST_LOW_B[] = { 0x73, 0x72, 0x74 };
static const uint8_t LIST_LOW_PASS[] = { 0xa3, 0xa2, 0xa4 };
static const uint8_t LIST_SHELF[] = { 0xab, 0xaa, 0xac };
static const uint8_t LIST_MID[] = { 0xa9, 0xa8, 0xa7, 0xa6, 0xa5 };
static const uint8_t LIST_DRY_WET[] = { 0xad, 0xb0, 0xb1, 0xb3 };

typedef struct {
	SS_XGEffectProcessor proc;
	SS_XGDSPProgram base;
	const XGDistPresetDef *preset;
	int kind; /* 0 distortion, 1 overdrive, 2 amp simulator */
	int high_pass_freq, low_pass_freq;
} XGDistortion;

#define DIST_FROM_PROG(p) ((XGDistortion *)((char *)(p) - offsetof(XGDistortion, base)))

static double clip_dist(double v) { return v > CLIP_HIGH ? CLIP_HIGH : (v < CLIP_LOW ? CLIP_LOW : v); }

static void dist_render(SS_XGDSPProgram *p, float *oL, float *oR, int n, double output_gain) {
	xg_var_mix_mono(p, n);
	const float *c = p->coefficients;
	const double drive = c[0x76], gain2 = c[0x83], gain3 = c[0x87], gain4 = c[0x8a], gain5 = c[0x8d], gain6 = c[0x90];
	const double mix1 = c[0x91], mix2 = c[0x92], mix3 = c[0x93], mix4 = c[0x94], mix5 = c[0x95], mix6 = c[0x96];
	const double level = c[0xa1];
	float *mono = p->var_mono;
	for(int i = 0; i < n; i++) {
		const double s1 = clip_dist(drive * mono[i]);
		const double s2 = clip_dist(s1 * gain2);
		const double s3 = clip_dist(s2 * gain3);
		const double s4 = clip_dist(s3 * gain4);
		const double s5 = clip_dist(s4 * gain5);
		const double s6 = clip_dist(s5 * gain6);
		mono[i] = (float)((s6 * mix6 + s5 * mix5 + s4 * mix4 + s3 * mix3 + s2 * mix2 + s1 * mix1) * level);
	}
	xg_var_filter_output(p, mono, n);
	xg_var_mix_output(p, mono, oL, oR, n, output_gain);
}

static void dist_drive(SS_XGDSPProgram *p, int drive, int level) {
	uint16_t *w = p->coefficient_words;
	const int gain = (drive * 499) / 0x7f + 13;
	w[0x76] = w[0x7a] = (uint16_t)gain;
	const double compensation = 169.0 / (drive < 11 ? (double)gain * gain : 2704.0);
	int output = (int)trunc((float)(compensation * XG_OUTPUT_LEVEL[level] * 512.0));
	if(output == 0 && level != 0) output = 1;
	w[0xa1] = (uint16_t)output;
	const uint8_t l1[] = { 0x76, 0x7a };
	xg_push_coefficients(p, l1, 2, 0);
	const uint8_t l2[] = { 0xa1 };
	xg_push_coefficients(p, l2, 1, 0);
}

static void dist_edge(SS_XGDSPProgram *p, int edge) {
	uint16_t *w = p->coefficient_words;
	const int stage = 0xff - edge;
	w[0x83] = 0x200;
	w[0x87] = w[0x8a] = w[0x8d] = w[0x90] = (uint16_t)stage;
	w[0x91] = 0;
	w[0x92] = w[0x93] = w[0x94] = w[0x95] = w[0x96] = 0x66;
	const uint8_t l1[] = { 0x83, 0x87, 0x8a, 0x8d, 0x90 };
	xg_push_coefficients(p, l1, 5, 0);
	const double x = stage / 128.0;
	const double response = (float)((float)(((1 + x) * x + 1) * x + 1) * x + 1) / 5.0;
	w[0x7d] = (uint16_t)(int)trunc((float)(512.0 / response));
	w[0x80] = 0x200;
	const uint8_t l2[] = { 0x7d, 0x80 };
	xg_push_coefficients(p, l2, 2, 0);
}

static void dist_dry_wet(SS_XGDSPProgram *p) {
	uint16_t *w = p->coefficient_words;
	const int mix = xg_mix_index(p);
	int wet = XG_PAN_RIGHT[mix];
	if(p->insertion) wet >>= 1;
	w[0xad] = w[0xb1] = (uint16_t)XG_PAN_LEFT[mix];
	w[0xb0] = w[0xb3] = (uint16_t)((VARIATION_GAIN * wet) >> 6);
	xg_push_coefficients(p, LIST_DRY_WET, 4, 0);
}

/* Amp type filters: two input filters, cabinet shelf, cabinet mid (shape, freq, gain, width). */
typedef struct { XGFilterShape shape; int freq, gain, width; } AmpFilter;
static const AmpFilter AMP_TYPES[4][4] = {
	{ {XG_FILTER_GAIN,0,70,0}, {XG_FILTER_GAIN,0,70,0}, {XG_FILTER_GAIN,0,64,0}, {XG_FILTER_GAIN,0,64,0} },
	{ {XG_FILTER_HIGHPASS,25,70,0}, {XG_FILTER_LOWPASS,48,70,0}, {XG_FILTER_LOWSHELF,25,76,0}, {XG_FILTER_HIGHSHELF,41,76,0} },
	{ {XG_FILTER_HIGHPASS,23,70,0}, {XG_FILTER_LOWPASS,51,70,0}, {XG_FILTER_LOWSHELF,26,69,0}, {XG_FILTER_PEAKING,34,58,19} },
	{ {XG_FILTER_HIGHPASS,26,70,0}, {XG_FILTER_LOWPASS,41,70,0}, {XG_FILTER_LOWSHELF,15,76,0}, {XG_FILTER_PEAKING,43,76,20} }
};

static void dist_convert(SS_XGDSPProgram *p, int param) {
	XGDistortion *d = DIST_FROM_PROG(p);
	const int16_t *pp = p->params;
	if(d->kind == 2) { /* AMP SIMULATOR */
		switch(param) {
			case 0: case 3: dist_drive(p, pp[0], pp[3]); break;
			case 1: {
				const AmpFilter *f = AMP_TYPES[pp[1]];
				xg_design_first_order(p, f[0].shape, f[0].freq, f[0].gain, LIST_LOW_A, 0);
				xg_design_first_order(p, f[1].shape, f[1].freq, f[1].gain, LIST_LOW_B, 0);
				xg_design_first_order(p, f[2].shape, f[2].freq, f[2].gain, LIST_SHELF, 0);
				xg_design_second_order(p, f[3].shape, f[3].freq, f[3].gain, f[3].width, LIST_MID);
				dist_convert(p, 2);
				break;
			}
			case 2: {
				int gain = 0x46;
				if(pp[1] == 1) gain = 0x3e;
				else if(pp[1] == 3) gain = 0x45;
				xg_design_first_order(p, XG_FILTER_LOWPASS, pp[2], gain, LIST_LOW_PASS, 0);
				break;
			}
			case 9: dist_dry_wet(p); break;
			case 10: dist_edge(p, pp[10]); break;
			default: break;
		}
	} else { /* DISTORTION / OVER DRIVE */
		switch(param) {
			case 16:
				xg_design_first_order(p, XG_FILTER_HIGHPASS, d->high_pass_freq, 0x46, LIST_LOW_A, 0);
				xg_design_first_order(p, XG_FILTER_LOWPASS, d->low_pass_freq, 0x46, LIST_LOW_B, 0);
				break;
			case 0: case 4: dist_drive(p, pp[0], pp[4]); break;
			case 1: case 2:
				xg_design_first_order(p, XG_FILTER_LOWSHELF, pp[1], pp[2], LIST_SHELF, 0);
				break;
			case 3:
				xg_design_first_order(p, XG_FILTER_LOWPASS, pp[3], 0x43, LIST_LOW_PASS, 0);
				break;
			case 6: case 7: case 8:
				xg_design_second_order(p, XG_FILTER_PEAKING, pp[6], pp[7], pp[8], LIST_MID);
				break;
			case 9: dist_dry_wet(p); break;
			case 10: dist_edge(p, pp[10]); break;
			default: break;
		}
	}
}

static const uint8_t INIT_ORDER_DIST[] = { 16, 0, 1, 3, 6, 9, 10 };
static const uint8_t INIT_ORDER_AMP[] = { 0, 1, 9, 10 };
static const uint8_t CONN_DIST[] = { 9 };

static SS_XGEffectProcessor *dist_create(const XGDistPresetDef *preset, int kind, int hp, int lp,
                                         double sr, int mb, float *mem, bool var) {
	(void)var;
	XGDistortion *d = (XGDistortion *)calloc(1, sizeof(*d));
	if(!d) return NULL;
	d->preset = preset; d->kind = kind; d->high_pass_freq = hp; d->low_pass_freq = lp;
	xg_program_init(&d->base, sr, mb, mem, 1, 2);
	d->base.words = preset->words; d->base.defaults = preset->defaults; d->base.type = preset->type;
	d->base.coefficient_list = XG_VAR_COEFFICIENT_LIST; d->base.coefficient_list_count = sizeof(XG_VAR_COEFFICIENT_LIST);
	d->base.address_list = XG_VAR_ADDRESS_LIST; d->base.address_list_count = sizeof(XG_VAR_ADDRESS_LIST);
	d->base.unwritten = XG_VAR_MONO_UNWRITTEN; d->base.unwritten_count = sizeof(XG_VAR_MONO_UNWRITTEN);
	d->base.connection_parameters = CONN_DIST; d->base.connection_parameters_count = sizeof(CONN_DIST);
	d->base.init_order = kind == 2 ? INIT_ORDER_AMP : INIT_ORDER_DIST;
	d->base.init_order_count = kind == 2 ? sizeof(INIT_ORDER_AMP) : sizeof(INIT_ORDER_DIST);
	if(kind == 2) {
		d->base.ranges[1][0] = 0; d->base.ranges[1][1] = 3;
		d->base.ranges[2][0] = 34; d->base.ranges[2][1] = 60;
	} else {
		d->base.ranges[1][0] = 8; d->base.ranges[1][1] = 40;
		d->base.ranges[2][0] = 52; d->base.ranges[2][1] = 76;
		d->base.ranges[3][0] = 34; d->base.ranges[3][1] = 60;
		d->base.ranges[6][0] = 28; d->base.ranges[6][1] = 54;
		d->base.ranges[7][0] = 52; d->base.ranges[7][1] = 76;
		d->base.ranges[8][0] = 10; d->base.ranges[8][1] = 120;
	}
	d->base.var_input_left = (float *)calloc(mb, sizeof(float));
	d->base.var_input_right = (float *)calloc(mb, sizeof(float));
	d->base.var_mono = (float *)calloc(mb, sizeof(float));
	d->base.var_dry_left = (float *)calloc(mb, sizeof(float));
	d->base.var_dry_right = (float *)calloc(mb, sizeof(float));
	d->base.convert = dist_convert; d->base.process = xg_variation_process;
	d->base.prepare_input = xg_var_scale_prepare_input; d->base.render = dist_render;
	d->base.reset_state = xg_var_mono_reset_state; d->base.push_hook = xg_var_mono_push_hook;
	return &d->proc;
}

static void dist_proc_reset(SS_XGEffectProcessor *self) { xg_program_reset(&((XGDistortion *)self)->base); }
static void dist_proc_set(SS_XGEffectProcessor *self, int param, int value) { xg_program_set_parameter(&((XGDistortion *)self)->base, param, value); }
static void dist_proc_process(SS_XGEffectProcessor *self, const float *iL, const float *iR, float *oL, float *oR, int n, bool ins) {
	SS_XGDSPProgram *p = &((XGDistortion *)self)->base; p->process(p, iL, iR, oL, oR, n, ins);
}
static void dist_proc_free(SS_XGEffectProcessor *self) {
	XGDistortion *d = (XGDistortion *)self;
	free(d->base.var_input_left); free(d->base.var_input_right);
	free(d->base.var_mono); free(d->base.var_dry_left); free(d->base.var_dry_right);
	free(d);
}

#define DIST_CREATE_FN(name, idx, kind, hp, lp) \
	SS_XGEffectProcessor *name(double sr, int mb, float *mem, bool var) { \
		SS_XGEffectProcessor *p = dist_create(&XG_DIST_PRESETS[idx], kind, hp, lp, sr, mb, mem, var); \
		if(p) { p->reset = dist_proc_reset; p->set_parameter = dist_proc_set; p->process = dist_proc_process; p->free = dist_proc_free; xg_program_reset(&((XGDistortion *)p)->base); } \
		return p; \
	}
DIST_CREATE_FN(ss_xg_distortion_create, 0, 0, 0, 0x36)
DIST_CREATE_FN(ss_xg_overdrive_create, 1, 1, 8, 0x2c)
DIST_CREATE_FN(ss_xg_amp_sim_create, 2, 2, 0, 0)