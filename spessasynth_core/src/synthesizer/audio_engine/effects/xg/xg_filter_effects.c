/*
 * xg_filter_effects.c
 * Category-3 filter variation programs (KARAOKE 1-3, AUTO WAH) and the
 * category-1 phaser (PHASER 1/2). Port of upstream dsp/karaoke/*.ts,
 * dsp/auto_wah/auto_wah.ts and dsp/phaser/*.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "xg_variation_program.h"
#include "xg_dsp_tables.h"
#include "xg_filter_tables.h"
#include "xg_filter_presets.h"

#if __has_include(<spessasynth_core/xg_effect.h>)
#include <spessasynth_core/xg_effect.h>
#else
#include "spessasynth/synthesizer/dsp/xg_effect.h"
#endif

/* ── KARAOKE ─────────────────────────────────────────────────────────────── */

typedef struct {
	SS_XGEffectProcessor proc;
	SS_XGDSPProgram base;
	const XGFilterPresetDef *preset;
	double filter_x, filter_y, low_y, echo_x;
	float *mono;
	float *dry_left;
	float *dry_right;
} XGKaraoke;

#define KAR_FROM_PROG(p) ((XGKaraoke *)((char *)(p) - offsetof(XGKaraoke, base)))

static const uint8_t KAR_LIST_HIGH_PASS[] = { 0x70, 0x6f, 0x71 };
static const uint8_t KAR_LIST_LOW_PASS[] = { 0x73, 0x72, 0x74 };
static const uint8_t KAR_LIST_DELAY[] = { 0x34, 0x2b, 0x2f };
static const uint8_t KAR_LIST_DENSITY_COEFFICIENT[] = {
	0x79, 0x78, 0x77, 0x76, 0x7d, 0x7c, 0x7b, 0x7a, 0xb2, 0xb1, 0xb0, 0xaf, 0xa4, 0xa3, 0xa2, 0xa1
};
static const uint8_t KAR_LIST_DENSITY_ADDRESS[] = { 0x28, 0x25, 0x29, 0x26, 0x3c, 0x37, 0x36, 0x33 };
static const uint8_t KAR_LIST_DRY[] = { 0xb9 };
static const uint8_t KAR_LIST_WET[] = { 0xbb };
static const uint8_t KAR_LIST_DRY_WET[] = { 0xae, 0xac };
static const uint8_t KAR_LIST_MONO_INPUT[] = { 0x6d, 0x6e };

static void kar_render(SS_XGDSPProgram *p, float *oL, float *oR, int n, double output_gain) {
	XGKaraoke *k = KAR_FROM_PROG(p);
	float *memory = p->memory;
	const float *c = p->coefficients;
	const float *inL = p->var_input_left;
	const float *inR = p->var_input_right;
	float *mono = k->mono;
	float *dryL = k->dry_left;
	float *dryR = k->dry_right;
	const double leftGain = c[0x6d], rightGain = c[0x6e], dryLeftGain = c[0xb9], dryRightGain = c[0xac];
	const double hb1 = c[0x6f], hb0 = c[0x70], ha1 = c[0x71], lb1 = c[0x72], lb0 = c[0x73], la1 = c[0x74];
	double filterX = k->filter_x, filterY = k->filter_y, lowY = k->low_y, echoX = k->echo_x;
	int pointer = p->pointer;
	for(int i = 0; i < n; i++) {
		const double l = inL[i], r = inR[i];
		dryL[i] = (float)(dryLeftGain * l);
		dryR[i] = (float)(dryRightGain * r);
		const double x = leftGain * l + rightGain * r;
		const double y = ha1 * filterY + hb1 * filterX + hb0 * x;
		lowY = lb1 * filterY + la1 * lowY + y * lb0;
		filterX = x;
		filterY = y;
		mono[i] = (float)lowY;
	}
	const size_t mask = p->mask;
	const int32_t *t = p->taps;
	const int32_t t25 = t[0x25], t26 = t[0x26], t28 = t[0x28], t29 = t[0x29], t2b = t[0x2b], t2f = t[0x2f];
	const int32_t t33 = t[0x33], t34 = t[0x34], t36 = t[0x36], t37 = t[0x37], t38 = t[0x38], t3c = t[0x3c];
	const double outL = c[0xbb] * output_gain, outR = c[0xae] * output_gain;
	for(int i = 0; i < n; i++) {
		const double x = mono[i];
		const size_t k25 = (t25 + pointer) & mask;
		memory[(t28 + pointer) & mask] = (float)(c[0x77] * x + memory[k25] * c[0x76]);
		const size_t k26 = (t26 + pointer) & mask;
		const double diffused = c[0x79] * x + memory[k25] * c[0x78];
		memory[(t29 + pointer) & mask] = (float)(diffused * c[0x7b] + memory[k26] * c[0x7a]);
		const size_t k34 = (t34 + pointer) & mask;
		memory[(t38 + pointer) & mask] = (float)(c[0xa5] * echoX +
			(diffused * c[0x7d] + memory[k26] * c[0x7c]) * c[0xa7] + memory[k34] * c[0xa6]);
		echoX = memory[k34];
		const double left = memory[(t2b + pointer) & mask] * c[0x8f];
		const size_t k37 = (t37 + pointer) & mask;
		memory[(t3c + pointer) & mask] = (float)(left * c[0xb0] + memory[k37] * c[0xaf]);
		const double wetL = left * c[0xb2] + memory[k37] * c[0xb1];
		const double right = memory[(t2f + pointer) & mask] * c[0x9c];
		const size_t k33 = (t33 + pointer) & mask;
		memory[(t36 + pointer) & mask] = (float)(right * c[0xa2] + memory[k33] * c[0xa1]);
		const double wetR = right * c[0xa4] + memory[k33] * c[0xa3];
		oL[i] = (float)(outL * wetL + dryL[i] * output_gain);
		oR[i] = (float)(outR * wetR + dryR[i] * output_gain);
		pointer = (pointer - 1) & (int)mask;
	}
	k->filter_x = filterX; k->filter_y = filterY; k->low_y = lowY; k->echo_x = echoX;
	p->pointer = pointer;
}

static void kar_reset_state(SS_XGDSPProgram *p) {
	XGKaraoke *k = KAR_FROM_PROG(p);
	k->filter_x = k->filter_y = k->low_y = 0;
	k->echo_x = 0;
	p->lfo_phase = 0;
}

static void kar_convert(SS_XGDSPProgram *p, int param) {
	const int16_t *pp = p->params;
	uint16_t *w = p->coefficient_words;
	uint16_t *a = p->address_words;
	switch(param) {
		case 0: {
			const int delay = (int16_t)xg_to_address_100us(XG_KARAOKE_DELAY[pp[0]]) + xg_signed_address(p, 0x3e);
			a[0x2f] = a[0x2b] = a[0x34] = (uint16_t)(delay & 0xffff);
			xg_push_addresses(p, KAR_LIST_DELAY, 3, 0);
			break;
		}
		case 1: {
			w[0xa5] = w[0xa6] = (uint16_t)((((pp[1] - 0x40) * 125) >> 5) & 0x3ff);
			const uint8_t l[] = { 0xa6, 0xa5 };
			xg_push_coefficients(p, l, 2, 0);
			break;
		}
		case 2: xg_design_first_order(p, XG_FILTER_HIGHPASS, pp[2], 0x40, KAR_LIST_HIGH_PASS, 0); break;
		case 3: xg_design_first_order(p, XG_FILTER_LOWPASS, pp[3], 0x40, KAR_LIST_LOW_PASS, 0); break;
		case 9: {
			const int mix = xg_mix_index(p);
			w[0xac] = w[0xb9] = (uint16_t)(XG_MIX_DRY[mix] & 0x3ff);
			w[0xae] = w[0xbb] = (uint16_t)(XG_MIX_WET[mix] & 0x3ff);
			xg_push_coefficients(p, KAR_LIST_DRY, 1, 0);
			xg_push_coefficients(p, KAR_LIST_WET, 1, 0);
			xg_push_coefficients(p, KAR_LIST_DRY_WET, 2, 0);
			break;
		}
		case 10:
			xg_density_allpasses(p, pp[10], 10, 1, 0, KAR_LIST_DENSITY_COEFFICIENT, KAR_LIST_DENSITY_ADDRESS);
			xg_push_coefficients(p, KAR_LIST_DENSITY_COEFFICIENT, 16, 0);
			break;
		case 16:
			w[0x6d] = w[0x6e] = (uint16_t)(p->insertion ? 0xb5 : 0x16a);
			xg_push_coefficients(p, KAR_LIST_MONO_INPUT, 2, 0);
			break;
		default: break;
	}
}

/* ── AUTO WAH ────────────────────────────────────────────────────────────── */

typedef struct {
	SS_XGEffectProcessor proc;
	SS_XGDSPProgram base;
	const XGFilterPresetDef *preset;
	double eq_xl, eq_yl, eq_zl, eq_xr, eq_yr, eq_zr;
	double band_l, low_l, band_r, low_r, frequency;
	int lfo_counter;
} XGAutoWah;

#define WAH_FROM_PROG(p) ((XGAutoWah *)((char *)(p) - offsetof(XGAutoWah, base)))

static const uint8_t WAH_LIST_LOW_RIGHT[] = { 0x70, 0x6f, 0x71 };
static const uint8_t WAH_LIST_LOW_LEFT[] = { 0x81, 0x80, 0x82 };
static const uint8_t WAH_LIST_HIGH_RIGHT[] = { 0x73, 0x72, 0x74 };
static const uint8_t WAH_LIST_HIGH_LEFT[] = { 0x84, 0x83, 0x85 };
static const uint8_t WAH_LIST_OUTPUT[] = { 0xb9, 0xba };
static const uint8_t WAH_LIST_DRY_WET[] = { 0xab, 0xad };

static void wah_render(SS_XGDSPProgram *p, float *oL, float *oR, int n, double output_gain) {
	XGAutoWah *w = WAH_FROM_PROG(p);
	const float *c = p->coefficients;
	const float *inL = p->var_input_left;
	const float *inR = p->var_input_right;
	const double lb0L = c[0x81], lb1L = c[0x80], la1L = c[0x82], hb0L = c[0x84], hb1L = c[0x83], ha1L = c[0x85];
	const double lb0R = c[0x70], lb1R = c[0x6f], la1R = c[0x71], hb0R = c[0x73], hb1R = c[0x72], ha1R = c[0x74];
	const double dryLeftGain = c[0xb9], dryRightGain = c[0xab], leftGain = c[0x88], leftToRight = c[0x94], rightGain = c[0x95];
	const double depth = c[0x86], offset = c[0x87], scale = c[0xbf];
	const double resonanceL = c[0x89], lowInL = c[0x8a], keepL = c[0x8b], lowFbL = c[0x8d];
	const double resonanceR = c[0x96], lowInR = c[0x97], keepR = c[0x98], lowFbR = c[0x9a];
	const double outL = c[0xba], outR = c[0xad];
	const int step = p->wah_step;
	double eqXL = w->eq_xl, eqYL = w->eq_yl, eqZL = w->eq_zl, eqXR = w->eq_xr, eqYR = w->eq_yr, eqZR = w->eq_zr;
	double bandL = w->band_l, lowL = w->low_l, bandR = w->band_r, lowR = w->low_r, frequency = w->frequency;
	int lfo_counter = w->lfo_counter;
	uint32_t phase = p->lfo_phase;
	for(int i = 0; i < n; i++) {
		double x = inL[i];
		double y = lb0L * x + la1L * eqYL + lb1L * eqXL;
		eqZL = hb1L * eqYL + ha1L * eqZL + y * hb0L;
		eqXL = x; eqYL = y;
		x = inR[i];
		y = la1R * eqYR + lb0R * x + lb1R * eqXR;
		eqZR = hb1R * eqYR + ha1R * eqZR + y * hb0R;
		eqXR = x; eqYR = y;
		const double left = eqZL, right = eqZR;
		const double wetInL = leftGain * left;
		const double wetInR = leftToRight * left + rightGain * right;
		if((lfo_counter++ & 3) == 0) {
			phase = (phase + (uint32_t)step) & XG_PHASE_MASK;
			const double v = xg_chop32(xg_chop32((double)xg_triangle(phase) * depth) - offset);
			const int nn = (int)trunc(v);
			frequency = xg_chop32(xg_chop32(v - nn + 1) * xg_chop32((double)(1 << (nn & 0x1f)) * scale));
			if(frequency > 1) frequency = 1; else if(frequency < -1) frequency = -1;
		}
		bandL = (float)(keepL * bandL + (lowInL * lowL + resonanceL * bandL + wetInL) * frequency);
		lowL = (float)(frequency * bandL + lowFbL * lowL);
		bandR = (float)(keepR * bandR + (resonanceR * bandR + lowInR * lowR + wetInR) * frequency);
		lowR = (float)(frequency * bandR + lowFbR * lowR);
		oL[i] = (float)((outL * bandL + dryLeftGain * left) * output_gain);
		oR[i] = (float)((outR * bandR + dryRightGain * right) * output_gain);
	}
	w->eq_xl = eqXL; w->eq_yl = eqYL; w->eq_zl = eqZL; w->eq_xr = eqXR; w->eq_yr = eqYR; w->eq_zr = eqZR;
	w->band_l = bandL; w->low_l = lowL; w->band_r = bandR; w->low_r = lowR; w->frequency = frequency;
	w->lfo_counter = lfo_counter & 3;
	p->lfo_phase = phase;
}

static void wah_reset_state(SS_XGDSPProgram *p) {
	XGAutoWah *w = WAH_FROM_PROG(p);
	w->eq_xl = w->eq_yl = w->eq_zl = 0;
	w->eq_xr = w->eq_yr = w->eq_zr = 0;
	w->band_l = w->low_l = w->band_r = w->low_r = 0;
	w->frequency = 0;
	w->lfo_counter = 0;
	p->lfo_phase = 0;
}

static void wah_convert(SS_XGDSPProgram *p, int param) {
	const int16_t *pp = p->params;
	uint16_t *w = p->coefficient_words;
	switch(param) {
		case 0: {
			w[0x7e] = XG_LFO_RATE[pp[0]];
			const uint8_t l[] = { 0x7e };
			xg_push_coefficients(p, l, 1, 0);
			break;
		}
		case 1: case 2: {
			const int cutoff = XG_CUTOFF_OFFSET[pp[2]];
			w[0x87] = (uint16_t)cutoff;
			w[0x86] = (uint16_t)((((cutoff - 0x200) & 0x3ff) * pp[1]) / 0x7f);
			const uint8_t l1[] = { 0x87 };
			xg_push_coefficients(p, l1, 1, 0);
			const uint8_t l2[] = { 0x86 };
			xg_push_coefficients(p, l2, 1, 0);
			break;
		}
		case 3: {
			w[0x96] = w[0x89] = (uint16_t)(pp[3] < 11 ? 0x201 : ((int)trunc((float)(-5120.0 / pp[3])) & 0x3ff));
			const uint8_t l[] = { 0x89, 0x96 };
			xg_push_coefficients(p, l, 2, 0);
			break;
		}
		case 5: case 6:
			xg_design_first_order(p, XG_FILTER_LOWSHELF, pp[5], pp[6], WAH_LIST_LOW_RIGHT, 0);
			xg_design_first_order(p, XG_FILTER_LOWSHELF, pp[5], pp[6], WAH_LIST_LOW_LEFT, 0);
			break;
		case 7: case 8:
			xg_design_first_order(p, XG_FILTER_HIGHSHELF, pp[7], pp[8], WAH_LIST_HIGH_RIGHT, 0);
			xg_design_first_order(p, XG_FILTER_HIGHSHELF, pp[7], pp[8], WAH_LIST_HIGH_LEFT, 0);
			break;
		case 9: {
			const int mix = xg_mix_index(p);
			w[0xab] = w[0xb9] = (uint16_t)XG_PAN_LEFT[mix];
			w[0xad] = w[0xba] = (uint16_t)XG_PAN_RIGHT[mix];
			xg_push_coefficients(p, WAH_LIST_OUTPUT, 2, 0);
			xg_push_coefficients(p, WAH_LIST_DRY_WET, 2, 0);
			break;
		}
		default: break;
	}
}

/* ── PHASER ──────────────────────────────────────────────────────────────── */

typedef struct {
	SS_XGEffectProcessor proc;
	SS_XGDSPProgram base;
	const XGFilterPresetDef *preset;
	int kind; /* 0 phaser1, 1 phaser2 */
	double eq_xl, eq_yl, eq_zl, eq_xr, eq_yr, eq_zr;
	float chain_a[6];
	float chain_b[6];
} XGPhaser;

#define PHA_FROM_PROG(p) ((XGPhaser *)((char *)(p) - offsetof(XGPhaser, base)))

static const uint8_t PHA_LIST_LOW_LEFT[] = { 0x6e, 0x6d, 0x6f };
static const uint8_t PHA_LIST_HIGH_LEFT[] = { 0x71, 0x70, 0x72 };
static const uint8_t PHA_LIST_LOW_RIGHT[] = { 0x74, 0x73, 0x75 };
static const uint8_t PHA_LIST_HIGH_RIGHT[] = { 0x77, 0x76, 0x78 };

static void pha_render(SS_XGDSPProgram *p, float *oL, float *oR, int n, double output_gain) {
	XGPhaser *ph = PHA_FROM_PROG(p);
	const float *c = p->coefficients;
	const float *inL = p->var_input_left;
	const float *inR = p->var_input_right;
	const double lb0L = c[0x6e], lb1L = c[0x6d], la1L = c[0x6f], hb0L = c[0x71], hb1L = c[0x70], ha1L = c[0x72];
	const double lb0R = c[0x74], lb1R = c[0x73], la1R = c[0x75], hb0R = c[0x77], hb1R = c[0x76], ha1R = c[0x78];
	const double dryLeftGain = c[0xa2] * output_gain, dryRightGain = c[0xa6] * output_gain;
	const double leftGain = c[0x84], rightToLeft = c[0x85], rightGain = c[0x9f];
	const double selA3 = c[0x7b], selA4 = c[0x7c], selA5 = c[0x7d], selB3 = c[0x7e], selB4 = c[0x7f], selB5 = c[0x80];
	const double outA = c[0xa3], outB2 = c[0xa4], outB4 = c[0xa5], outRight = c[0xa7];
	const double feedAA = c[0x86], feedBA = c[0x87], feedAB = c[0xa0], feedBB = c[0xa1];
	const double biasA = c[0x82], depthA = c[0x83], biasB = c[0x9d], depthB = c[0x9e];
	const int step = p->sweep_step, offset = p->sweep_offset;
	float *a = ph->chain_a;
	float *b = ph->chain_b;
	double eqXL = ph->eq_xl, eqYL = ph->eq_yl, eqZL = ph->eq_zl, eqXR = ph->eq_xr, eqYR = ph->eq_yr, eqZR = ph->eq_zr;
	uint32_t phase = p->lfo_phase;
	for(int i = 0; i < n; i++) {
		double x = inL[i];
		double y = lb0L * x + la1L * eqYL + lb1L * eqXL;
		eqZL = hb1L * eqYL + ha1L * eqZL + y * hb0L;
		eqXL = x; eqYL = y;
		x = inR[i];
		y = la1R * eqYR + lb0R * x + lb1R * eqXR;
		eqZR = hb1R * eqYR + ha1R * eqZR + y * hb0R;
		eqXR = x; eqYR = y;
		const double left = eqZL, right = eqZR;
		const double wetInL = leftGain * left + rightToLeft * right;
		const double wetInR = rightGain * right;
		const double mixA = selA4 * a[4] + selA3 * a[3] + selA5 * a[5];
		const double mixB = selB5 * b[5] + selB4 * b[4] + selB3 * b[3];
		const double wetL = mixA * outA + outB4 * b[4] + outB2 * b[2];
		const double wetR = mixB * outRight;
		phase = (phase + (uint32_t)step) & XG_PHASE_MASK;
		const double vA = xg_chop32(xg_chop32((double)xg_triangle(phase) * depthA) + biasA);
		const double vB = xg_chop32(xg_chop32((double)xg_triangle((phase - (uint32_t)offset) & XG_PHASE_MASK) * depthB) + biasB);
		const int nA = (int)trunc(vA), nB = (int)trunc(vB);
		const double coefficientA = xg_chop32(1 - xg_chop32(xg_chop32((double)(1 << (nA & 0x1f)) * xg_chop32(vA - nA + 1)) / 256.0));
		const double coefficientB = xg_chop32(1 - xg_chop32(xg_chop32((double)(1 << (nB & 0x1f)) * xg_chop32(vB - nB + 1)) / 256.0));
		double input = mixB * feedBA + mixA * feedAA + wetInL;
		for(int kk = 1; kk < 6; kk++) {
			const double out = coefficientA * a[kk] + a[kk - 1] - input * coefficientA;
			a[kk - 1] = (float)input;
			input = out;
		}
		a[5] = (float)input;
		input = mixA * feedAB + mixB * feedBB + wetInR;
		for(int kk = 1; kk < 6; kk++) {
			const double out = coefficientB * b[kk] + b[kk - 1] - input * coefficientB;
			b[kk - 1] = (float)input;
			input = out;
		}
		b[5] = (float)input;
		oL[i] = (float)(wetL * output_gain + dryLeftGain * left);
		oR[i] = (float)(wetR * output_gain + dryRightGain * right);
	}
	ph->eq_xl = eqXL; ph->eq_yl = eqYL; ph->eq_zl = eqZL; ph->eq_xr = eqXR; ph->eq_yr = eqYR; ph->eq_zr = eqZR;
	p->lfo_phase = phase;
}

static void pha_reset_state(SS_XGDSPProgram *p) {
	XGPhaser *ph = PHA_FROM_PROG(p);
	ph->eq_xl = ph->eq_yl = ph->eq_zl = 0;
	ph->eq_xr = ph->eq_yr = ph->eq_zr = 0;
	memset(ph->chain_a, 0, sizeof(ph->chain_a));
	memset(ph->chain_b, 0, sizeof(ph->chain_b));
	p->lfo_phase = 0;
}

static void pha_sweep_rate(SS_XGDSPProgram *p) {
	p->coefficient_words[0x79] = XG_LFO_RATE[p->params[0]];
	const uint8_t l[] = { 0x79 };
	xg_push_coefficients(p, l, 1, 0);
}

static void pha_sweep_depth(SS_XGDSPProgram *p, int biasScaleB) {
	const int16_t *pp = p->params;
	uint16_t *w = p->coefficient_words;
	const int biasA = (pp[2] * 0x200) / 0x7f;
	const int biasB = (pp[2] * biasScaleB) / 0x7f;
	w[0x82] = (uint16_t)biasA;
	w[0x83] = (uint16_t)(((0x200 - biasA) * pp[1]) / 0x7f);
	w[0x9d] = (uint16_t)biasB;
	w[0x9e] = (uint16_t)(((0x200 - biasB) * pp[1]) / 0x7f);
	const uint8_t l1[] = { 0x83, 0x9e };
	xg_push_coefficients(p, l1, 2, 0);
	const uint8_t l2[] = { 0x82, 0x9d };
	xg_push_coefficients(p, l2, 2, 0);
}

static void pha_low_eq(SS_XGDSPProgram *p) {
	const int16_t *pp = p->params;
	xg_design_first_order(p, XG_FILTER_LOWSHELF, pp[5], pp[6], PHA_LIST_LOW_LEFT, 0);
	xg_design_first_order(p, XG_FILTER_LOWSHELF, pp[5], pp[6], PHA_LIST_LOW_RIGHT, 0);
}
static void pha_high_eq(SS_XGDSPProgram *p) {
	const int16_t *pp = p->params;
	xg_design_first_order(p, XG_FILTER_HIGHSHELF, pp[7], pp[8], PHA_LIST_HIGH_LEFT, 0);
	xg_design_first_order(p, XG_FILTER_HIGHSHELF, pp[7], pp[8], PHA_LIST_HIGH_RIGHT, 0);
}

static void pha_convert(SS_XGDSPProgram *p, int param) {
	XGPhaser *ph = PHA_FROM_PROG(p);
	const int16_t *pp = p->params;
	uint16_t *w = p->coefficient_words;
	if(ph->kind == 0) { /* PHASER 1 */
		static const uint16_t STAGES[5][5] = {
			{ 0x200, 0, 0, 0x200, 0 }, { 0, 0x200, 0, 0x200, 0 }, { 0, 0, 0x200, 0x200, 0 },
			{ 0, 0x200, 0, 0, 0x200 }, { 0, 0, 0x200, 0, 0x200 }
		};
		static const bool STAGE_FOURTH[5] = { false, false, false, true, true };
		const int mix = xg_mix_index(p);
		switch(param) {
			case 0: pha_sweep_rate(p); break;
			case 1: case 2: pha_sweep_depth(p, 0x200); break;
			case 3: {
				w[0x87] = xg_feedback_word(pp[3]);
				const uint8_t l[] = { 0x87 };
				xg_push_coefficients(p, l, 1, 0);
				break;
			}
			case 5: case 6: pha_low_eq(p); break;
			case 7: case 8: pha_high_eq(p); break;
			case 9: {
				w[0xa6] = w[0xa2] = (uint16_t)XG_PAN_LEFT[mix];
				w[0xa7] = (uint16_t)XG_PAN_RIGHT[mix];
				const uint8_t l1[] = { 0xa2 };
				xg_push_coefficients(p, l1, 1, 0);
				const uint8_t l2[] = { 0xa6, 0xa7 };
				xg_push_coefficients(p, l2, 2, 0);
				if(pp[10] < 9) {
					w[0xa4] = (uint16_t)XG_PAN_RIGHT[mix];
					const uint8_t l3[] = { 0xa4 };
					xg_push_coefficients(p, l3, 1, 0);
				} else {
					w[0xa5] = (uint16_t)XG_PAN_RIGHT[mix];
					const uint8_t l3[] = { 0xa5 };
					xg_push_coefficients(p, l3, 1, 0);
				}
				break;
			}
			case 10: {
				int s = pp[10]; if(s < 6) s = 6; if(s > 10) s = 10;
				const int idx = s - 6;
				w[0x7b] = STAGES[idx][0]; w[0x7c] = STAGES[idx][1]; w[0x7d] = STAGES[idx][2];
				w[0x7e] = STAGES[idx][3]; w[0x80] = STAGES[idx][4];
				w[0xa4] = (uint16_t)(STAGE_FOURTH[idx] ? 0 : XG_PAN_RIGHT[mix]);
				w[0xa5] = (uint16_t)(STAGE_FOURTH[idx] ? XG_PAN_RIGHT[mix] : 0);
				const uint8_t l1[] = { 0x7b, 0x7c, 0x7d, 0x7e };
				xg_push_coefficients(p, l1, 4, 0);
				const uint8_t l2[] = { 0x80 };
				xg_push_coefficients(p, l2, 1, 0);
				const uint8_t l3[] = { 0xa4, 0xa5 };
				xg_push_coefficients(p, l3, 2, 0);
				break;
			}
			case 16: {
				w[0x84] = w[0x85] = (uint16_t)(p->insertion ? 0x100 : 0x200);
				const uint8_t l[] = { 0x84, 0x85 };
				xg_push_coefficients(p, l, 2, 0);
				break;
			}
			default: break;
		}
	} else { /* PHASER 2 */
		switch(param) {
			case 0: pha_sweep_rate(p); break;
			case 1: case 2: pha_sweep_depth(p, 0x1e0); break;
			case 3: {
				w[0xa1] = w[0x86] = xg_feedback_word(pp[3]);
				const uint8_t l[] = { 0x86, 0xa1 };
				xg_push_coefficients(p, l, 2, 0);
				break;
			}
			case 5: case 6: pha_low_eq(p); break;
			case 7: case 8: pha_high_eq(p); break;
			case 9: {
				const int mix = xg_mix_index(p);
				w[0xa6] = w[0xa2] = (uint16_t)XG_PAN_LEFT[mix];
				w[0xa7] = w[0xa3] = (uint16_t)XG_PAN_RIGHT[mix];
				const uint8_t l1[] = { 0xa2, 0xa3 };
				xg_push_coefficients(p, l1, 2, 0);
				const uint8_t l2[] = { 0xa6, 0xa7 };
				xg_push_coefficients(p, l2, 2, 0);
				break;
			}
			case 10: {
				const int stage = pp[10] < 4 ? 0 : (pp[10] == 4 ? 1 : 2);
				w[0x7e] = w[0x7b] = (uint16_t)(stage == 0 ? 0x200 : 0);
				w[0x7f] = w[0x7c] = (uint16_t)(stage == 1 ? 0x200 : 0);
				w[0x80] = w[0x7d] = (uint16_t)(stage == 2 ? 0x200 : 0);
				const uint8_t l[] = { 0x7b, 0x7c, 0x7d, 0x7e, 0x7f, 0x80 };
				xg_push_coefficients(p, l, 6, 0);
				break;
			}
			case 12: {
				w[0x9c] = xg_phase_word(pp[12]);
				const uint8_t l[] = { 0x9c };
				xg_push_coefficients(p, l, 1, 0);
				break;
			}
			default: break;
		}
	}
}

/* ── Creation ────────────────────────────────────────────────────────────── */

static const uint8_t INIT_ORDER_KAR[] = { 0, 1, 2, 3, 9, 10, 16 };
static const uint8_t CONN_KAR[] = { 9, 16 };
static const uint8_t INIT_ORDER_WAH[] = { 0, 1, 3, 5, 7, 9 };
static const uint8_t CONN_WAH[] = { 9 };
static const uint8_t INIT_ORDER_PHA1[] = { 0, 1, 3, 5, 7, 9, 10, 16 };
static const uint8_t CONN_PHA1[] = { 9, 16 };
static const uint8_t INIT_ORDER_PHA2[] = { 0, 1, 3, 5, 7, 9, 10, 12 };
static const uint8_t CONN_PHA2[] = { 9 };

static SS_XGEffectProcessor *kar_create(const XGFilterPresetDef *preset, double sr, int mb, float *mem, bool var) {
	(void)var;
	XGKaraoke *k = (XGKaraoke *)calloc(1, sizeof(*k));
	if(!k) return NULL;
	k->preset = preset;
	size_t length = (size_t)ceil((XG_VAR_MEMORY_SIZE * sr) / XG_DSP_SAMPLE_RATE);
	size_t pow2 = 1; while(pow2 < length) pow2 <<= 1;
	xg_program_init(&k->base, sr, mb, mem, pow2, 3);
	k->base.words = preset->words; k->base.defaults = preset->defaults; k->base.type = preset->type;
	k->base.coefficient_list = XG_VAR_COEFFICIENT_LIST; k->base.coefficient_list_count = sizeof(XG_VAR_COEFFICIENT_LIST);
	k->base.address_list = XG_VAR_ADDRESS_LIST; k->base.address_list_count = sizeof(XG_VAR_ADDRESS_LIST);
	k->base.unwritten = XG_VAR_FILTER_UNWRITTEN; k->base.unwritten_count = sizeof(XG_VAR_FILTER_UNWRITTEN);
	k->base.init_order = INIT_ORDER_KAR; k->base.init_order_count = sizeof(INIT_ORDER_KAR);
	k->base.connection_parameters = CONN_KAR; k->base.connection_parameters_count = sizeof(CONN_KAR);
	k->base.ranges[1][0] = 1; k->base.ranges[1][1] = 127;
	k->base.ranges[2][0] = 0; k->base.ranges[2][1] = 52;
	k->base.ranges[3][0] = 34; k->base.ranges[3][1] = 60;
	k->base.ranges[10][0] = preset->density; k->base.ranges[10][1] = preset->density;
	k->base.var_input_left = (float *)calloc(mb, sizeof(float));
	k->base.var_input_right = (float *)calloc(mb, sizeof(float));
	k->mono = (float *)calloc(mb, sizeof(float));
	k->dry_left = (float *)calloc(mb, sizeof(float));
	k->dry_right = (float *)calloc(mb, sizeof(float));
	k->base.convert = kar_convert; k->base.process = xg_variation_process;
	k->base.prepare_input = xg_var_scale_prepare_input; k->base.render = kar_render;
	k->base.reset_state = kar_reset_state; k->base.push_hook = xg_var_filter_push_hook;
	return &k->proc;
}

static SS_XGEffectProcessor *wah_create(const XGFilterPresetDef *preset, double sr, int mb, float *mem, bool var) {
	(void)var;
	XGAutoWah *w = (XGAutoWah *)calloc(1, sizeof(*w));
	if(!w) return NULL;
	w->preset = preset;
	xg_program_init(&w->base, sr, mb, mem, 1, 3);
	w->base.words = preset->words; w->base.defaults = preset->defaults; w->base.type = preset->type;
	w->base.coefficient_list = XG_VAR_COEFFICIENT_LIST; w->base.coefficient_list_count = sizeof(XG_VAR_COEFFICIENT_LIST);
	w->base.address_list = XG_VAR_ADDRESS_LIST; w->base.address_list_count = sizeof(XG_VAR_ADDRESS_LIST);
	w->base.unwritten = XG_VAR_FILTER_UNWRITTEN; w->base.unwritten_count = sizeof(XG_VAR_FILTER_UNWRITTEN);
	w->base.init_order = INIT_ORDER_WAH; w->base.init_order_count = sizeof(INIT_ORDER_WAH);
	w->base.connection_parameters = CONN_WAH; w->base.connection_parameters_count = sizeof(CONN_WAH);
	w->base.ranges[3][0] = 10; w->base.ranges[3][1] = 120;
	w->base.ranges[5][0] = 8; w->base.ranges[5][1] = 40;
	w->base.ranges[6][0] = 52; w->base.ranges[6][1] = 76;
	w->base.ranges[7][0] = 28; w->base.ranges[7][1] = 58;
	w->base.ranges[8][0] = 52; w->base.ranges[8][1] = 76;
	w->base.var_input_left = (float *)calloc(mb, sizeof(float));
	w->base.var_input_right = (float *)calloc(mb, sizeof(float));
	w->base.convert = wah_convert; w->base.process = xg_variation_process;
	w->base.prepare_input = xg_var_scale_prepare_input; w->base.render = wah_render;
	w->base.reset_state = wah_reset_state; w->base.push_hook = xg_var_filter_push_hook;
	return &w->proc;
}

static SS_XGEffectProcessor *pha_create(const XGFilterPresetDef *preset, int kind, double sr, int mb, float *mem, bool var) {
	(void)var;
	XGPhaser *ph = (XGPhaser *)calloc(1, sizeof(*ph));
	if(!ph) return NULL;
	ph->preset = preset; ph->kind = kind;
	xg_program_init(&ph->base, sr, mb, mem, 1, 1);
	ph->base.words = preset->words; ph->base.defaults = preset->defaults; ph->base.type = preset->type;
	ph->base.coefficient_list = XG_VAR_COEFFICIENT_LIST; ph->base.coefficient_list_count = sizeof(XG_VAR_COEFFICIENT_LIST);
	ph->base.address_list = XG_VAR_ADDRESS_LIST; ph->base.address_list_count = sizeof(XG_VAR_ADDRESS_LIST);
	ph->base.unwritten = XG_VAR_PHASER_UNWRITTEN; ph->base.unwritten_count = sizeof(XG_VAR_PHASER_UNWRITTEN);
	ph->base.init_order = kind == 0 ? INIT_ORDER_PHA1 : INIT_ORDER_PHA2;
	ph->base.init_order_count = kind == 0 ? sizeof(INIT_ORDER_PHA1) : sizeof(INIT_ORDER_PHA2);
	ph->base.connection_parameters = kind == 0 ? CONN_PHA1 : CONN_PHA2;
	ph->base.connection_parameters_count = kind == 0 ? sizeof(CONN_PHA1) : sizeof(CONN_PHA2);
	ph->base.ranges[3][0] = 1; ph->base.ranges[3][1] = 127;
	ph->base.ranges[5][0] = 8; ph->base.ranges[5][1] = 40;
	ph->base.ranges[6][0] = 52; ph->base.ranges[6][1] = 76;
	ph->base.ranges[7][0] = 28; ph->base.ranges[7][1] = 58;
	ph->base.ranges[8][0] = 52; ph->base.ranges[8][1] = 76;
	if(kind == 0) { ph->base.ranges[10][0] = 6; ph->base.ranges[10][1] = 10; }
	else { ph->base.ranges[10][0] = 3; ph->base.ranges[10][1] = 5; ph->base.ranges[12][0] = 4; ph->base.ranges[12][1] = 124; }
	ph->base.var_input_left = (float *)calloc(mb, sizeof(float));
	ph->base.var_input_right = (float *)calloc(mb, sizeof(float));
	ph->base.convert = pha_convert; ph->base.process = xg_variation_process;
	ph->base.prepare_input = xg_var_scale_prepare_input; ph->base.render = pha_render;
	ph->base.reset_state = pha_reset_state; ph->base.push_hook = xg_var_phaser_push_hook;
	return &ph->proc;
}

#define FILT_PROC_WRAP(prefix, type, freebody) \
	static void prefix##_proc_reset(SS_XGEffectProcessor *self) { xg_program_reset(&((type *)self)->base); } \
	static void prefix##_proc_set(SS_XGEffectProcessor *self, int param, int value) { xg_program_set_parameter(&((type *)self)->base, param, value); } \
	static void prefix##_proc_process(SS_XGEffectProcessor *self, const float *iL, const float *iR, float *oL, float *oR, int n, bool ins) { \
		SS_XGDSPProgram *p = &((type *)self)->base; p->process(p, iL, iR, oL, oR, n, ins); } \
	static void prefix##_proc_free(SS_XGEffectProcessor *self) { type *x = (type *)self; freebody; free(x); }
FILT_PROC_WRAP(kar, XGKaraoke, free(x->base.var_input_left); free(x->base.var_input_right); free(x->mono); free(x->dry_left); free(x->dry_right))
FILT_PROC_WRAP(wah, XGAutoWah, free(x->base.var_input_left); free(x->base.var_input_right))
FILT_PROC_WRAP(pha, XGPhaser, free(x->base.var_input_left); free(x->base.var_input_right))

#define KAR_CREATE_FN(name, idx) \
	SS_XGEffectProcessor *name(double sr, int mb, float *mem, bool var) { \
		SS_XGEffectProcessor *p = kar_create(&XG_FILTER_PRESETS[idx], sr, mb, mem, var); \
		if(p) { p->reset = kar_proc_reset; p->set_parameter = kar_proc_set; p->process = kar_proc_process; p->free = kar_proc_free; xg_program_reset(&((XGKaraoke *)p)->base); } \
		return p; \
	}
KAR_CREATE_FN(ss_xg_karaoke1_create, 0)
KAR_CREATE_FN(ss_xg_karaoke2_create, 1)
KAR_CREATE_FN(ss_xg_karaoke3_create, 2)

SS_XGEffectProcessor *ss_xg_auto_wah_create(double sr, int mb, float *mem, bool var) {
	SS_XGEffectProcessor *p = wah_create(&XG_FILTER_PRESETS[3], sr, mb, mem, var);
	if(p) { p->reset = wah_proc_reset; p->set_parameter = wah_proc_set; p->process = wah_proc_process; p->free = wah_proc_free; xg_program_reset(&((XGAutoWah *)p)->base); }
	return p;
}
SS_XGEffectProcessor *ss_xg_phaser1_create(double sr, int mb, float *mem, bool var) {
	SS_XGEffectProcessor *p = pha_create(&XG_FILTER_PRESETS[4], 0, sr, mb, mem, var);
	if(p) { p->reset = pha_proc_reset; p->set_parameter = pha_proc_set; p->process = pha_proc_process; p->free = pha_proc_free; xg_program_reset(&((XGPhaser *)p)->base); }
	return p;
}
SS_XGEffectProcessor *ss_xg_phaser2_create(double sr, int mb, float *mem, bool var) {
	SS_XGEffectProcessor *p = pha_create(&XG_FILTER_PRESETS[5], 1, sr, mb, mem, var);
	if(p) { p->reset = pha_proc_reset; p->set_parameter = pha_proc_set; p->process = pha_proc_process; p->free = pha_proc_free; xg_program_reset(&((XGPhaser *)p)->base); }
	return p;
}