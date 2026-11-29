/**
 * auto_wah.c
 * AutoWah (0x0121).
 *
 * Port of upstream effects/insertion/auto_wah.ts.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "../blocks/first_order_filter.h"
#include "../blocks/mono_mix.h"
#include "../blocks/mono_pan.h"
#include "../blocks/wah.h"

/* ═══════════════════════════════════════════════════════════════════════════
 * 6.  AutoWah (0x0121)
 * ═══════════════════════════════════════════════════════════════════════════ */

#define AW_SENS_COEFF 27.0
#define AW_PEAK_DB 28.0
#define AW_HPF_Q_DB -28.0
#define AW_HPF_FC 400.0
#define AW_MANUAL_SCALE 0.62
#define AW_FC_SMOOTH 0.005
#define AW_DEPTH_MUL 5.0
#define AW_LFO_SMOOTH (AW_DEPTH_MUL * 0.5)


static void aw_set_manual(SS_AutoWahFX *e, int value) {
	double target = value * AW_MANUAL_SCALE;
	int fl = (int)target, cl = fl + 1;
	if(fl < 0) fl = 0;
	if(fl > 127) fl = 127;
	if(cl > 127) cl = 127;
	double frac = target - fl;
	e->manual = ss_ivc_manual(fl) + (ss_ivc_manual(cl) - ss_ivc_manual(fl)) * frac;
}

static void aw_update_shelves(SS_AutoWahFX *e) {
	ss_compute_shelf(&e->ls_c, e->low_gain, 200.0, e->sample_rate, 1);
	ss_compute_shelf(&e->hs_c, e->hi_gain, 4000.0, e->sample_rate, 0);
}

void ss_auto_wah_process(SS_InsertionProcessor *self,
                       const float *iL, const float *iR,
                       float *oL, float *oR,
                       float *oRev, float *oCho, float *oDel,
                       int start, int n) {
	SS_AutoWahFX *e = (SS_AutoWahFX *)self;
	double rev = self->send_level_to_reverb;
	double cho = self->send_level_to_chorus;
	double del = self->send_level_to_delay;

	double rate_inc = e->rate / (float)e->sample_rate;
	double peak = pow(10.0, (e->peak / 127.0 * AW_PEAK_DB) / 20.0);
	double hpf_peak = pow(10.0, (e->peak / 127.0 * AW_HPF_Q_DB) / 20.0);
	double pol = (e->polarity == 0) ? -1.0 : AW_DEPTH_MUL;
	double depth = (e->depth / 127.0) * pol;
	double sens = e->sens / 127.0;

	int pan_idx = (int)(e->pan + 64);
	if(pan_idx < 0) pan_idx = 0;
	if(pan_idx > 127) pan_idx = 127;
	double gainL = ss_pan_table_left[pan_idx];
	double gainR = ss_pan_table_right[pan_idx];

	double phase = e->phase;
	double last_fc = e->last_fc;
	double env = e->envelope;
	double atk = e->attack_coeff, rel = e->release_coeff;

	for(int i = 0; i < n; i++) {
		/* Mono: average L+R */
		double s = ss_apply_shelves((iL[i] + iR[i]) * 0.5,
		                         &e->ls_c, &e->ls_s,
		                         &e->hs_c, &e->hs_s);

		double rect = fabs(s);
		if(rect > env)
			env = atk * env + (1.0 - atk) * rect;
		else
			env = rel * env + (1.0 - rel) * rect;

		double lfo = 2.0 * fabs(phase - 0.5) * depth;
		if((phase += rate_inc) >= 1.0) phase -= 1.0;

		double lfo_mul;
		if(lfo >= AW_LFO_SMOOTH || pol < 0)
			lfo_mul = 1.0;
		else
			lfo_mul = sin(lfo * M_PI / (2.0 * AW_LFO_SMOOTH));

		double base = e->manual * (1.0 + sens * env * AW_SENS_COEFF);
		double fc = base * (1.0 + lfo_mul * lfo);
		if(fc < 20.0) fc = 20.0;
		double target = fc < 10.0 ? 10.0 : fc;
		last_fc += (target - last_fc) * AW_FC_SMOOTH;

		ss_compute_lpf(&e->coeffs, last_fc, peak, e->sample_rate);

		double proc = s;
		if(e->fil_type == 1) {
			ss_compute_hpf(&e->hp_coeffs, AW_HPF_FC, hpf_peak, e->sample_rate);
			proc = ss_biquad_process(&e->hp_coeffs, &e->hp_state, proc);
		}
		double mono = (float)ss_biquad_process(&e->coeffs, &e->state, proc) * e->level;

		oL[start + i] = (float)((double)oL[start + i] + mono * gainL);
		oR[start + i] = (float)((double)oR[start + i] + mono * gainR);
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
	e->phase = phase;
	e->last_fc = last_fc;
	e->envelope = (float)env;
}

void ss_auto_wah_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_AutoWahFX *e = (SS_AutoWahFX *)self;
	switch(p) {
		case 0x03:
			e->fil_type = v;
			break;
		case 0x04:
			e->sens = (double)v;
			break;
		case 0x05:
			aw_set_manual(e, v);
			break;
		case 0x06:
			e->peak = (double)v;
			break;
		case 0x07:
			e->rate = ss_ivc_rate1(v);
			break;
		case 0x08:
			e->depth = (double)v;
			break;
		case 0x09:
			e->polarity = v;
			break;
		case 0x13:
			e->low_gain = (double)(v - 64);
			break;
		case 0x14:
			e->hi_gain = (double)(v - 64);
			break;
		case 0x15:
			e->pan = (double)(v - 64);
			break;
		case 0x16:
			e->level = (double)v / 127.0;
			break;
		default:
			break;
	}
	aw_update_shelves(e);
}

static void aw_reset_impl(SS_AutoWahFX *e) {
	e->fil_type = 1;
	e->sens = 0;
	e->peak = 62;
	e->rate = 2.05;
	e->depth = 72;
	e->polarity = 1;
	e->low_gain = 0;
	e->hi_gain = 0;
	e->pan = 0;
	e->level = 96.0 / 127.0;
	e->phase = 0.2;
	aw_set_manual(e, 68);
	e->last_fc = e->manual;
	/* Upstream's reset zeroes the filter states but leaves the envelope
	 * follower and the coefficients alone — reset runs on a live effect
	 * every time the EFX type changes, and the wah carries its envelope
	 * across rather than restarting from silence.  Both are initialized
	 * at construction instead. */
	ss_biquad_zero(&e->state);
	ss_biquad_zero(&e->hp_state);
	ss_biquad_zero(&e->ls_s);
	ss_biquad_zero(&e->hs_s);
	aw_update_shelves(e);
}

void ss_auto_wah_reset(SS_InsertionProcessor *self) {
	aw_reset_impl((SS_AutoWahFX *)self);
}
static void aw_free(SS_InsertionProcessor *self) {
	free(self);
}

void ss_auto_wah_init(SS_AutoWahFX *e, uint32_t type, uint32_t sample_rate, bool owned) {
	e->base.type = type;
	e->base.send_level_to_reverb = owned ? 40.0 / 128.0 * 2.0 : 0.0;
	e->base.send_level_to_chorus = 0;
	e->base.send_level_to_delay = 0;
	e->base.process = ss_auto_wah_process;
	e->base.set_parameter = ss_auto_wah_set_param;
	e->base.reset = ss_auto_wah_reset;
	e->base.free = owned ? aw_free : NULL;
	e->sample_rate = (double)sample_rate;
	e->attack_coeff = exp(-1.0 / (0.1 * sample_rate));
	e->release_coeff = exp(-1.0 / (0.1 * sample_rate));
	ss_biquad_identity(&e->coeffs);
	ss_biquad_identity(&e->hp_coeffs);
	ss_biquad_identity(&e->ls_c);
	ss_biquad_identity(&e->hs_c);
	aw_reset_impl(e);
}

/* ── Standalone Auto Wah: the Sound Canvas VA model ──────────────────────── */
/* L+R -> wah -> EQ -> pan. Parameters: 1 filter type (LPF/BPF), 2 sens,
 * 3 manual, 4 peak, 5 rate (Rate1), 6 depth, 7 polarity, 17 low gain,
 * 18 high gain, 19 pan, 20 level. Control source 1 moves the manual, source 2
 * the rate. Port of upstream effects/gs/implementation/dsp/effects/auto_wah.ts.
 * The legacy body above stays for PhAutoWah, which embeds it. */

#define AW_LOW_200 224.5
#define AW_HIGH_4K 3969.0

typedef struct {
	SS_InsertionProcessor base;
	double sample_rate;
	uint8_t parameters[20];
	int8_t control[2];
	SS_EFXMonoMix mix;
	SS_EFXWah wah;
	SS_GSFirstOrder lowS, highS;
	SS_EFXMonoPan pan;
} SS_GSAutoWahFX;

static const uint8_t AW_DEFAULTS[20] = {
	0x01, 0x00, 0x44, 0x3e, 0x28, 0x48, 0x01, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x40, 0x60
};

static int aw_controlled(const SS_GSAutoWahFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void aw_update(SS_GSAutoWahFX *e) {
	const uint8_t *p = e->parameters;
	ss_efx_wah_set_filter_type(&e->wah, p[0] == 1);
	ss_efx_wah_set_peak(&e->wah, p[3]);
	ss_efx_wah_set_sensitivity(&e->wah, ss_efx_level_gain(p[1]));
	ss_efx_wah_set_manual(&e->wah, ss_efx_level_gain(aw_controlled(e, 0, 2)));
	ss_efx_wah_set_rate(&e->wah, ss_efx_rate1(aw_controlled(e, 1, 4)));
	ss_efx_wah_set_depth(&e->wah, ss_efx_modulation_depth(p[5]) / 16.0);
	ss_efx_wah_set_polarity(&e->wah, p[6] == 1);
	ss_gs_fo_low_shelf(&e->lowS, AW_LOW_200, ss_efx_shelf_gain(p[16]));
	ss_gs_fo_high_shelf(&e->highS, AW_HIGH_4K, ss_efx_shelf_gain(p[17]));
	/* The pan stage has a gain of 4. */
	ss_efx_mono_pan_set(&e->pan, p[18], ss_efx_level_gain(p[19]) * 4 * SS_EFX_STAGE_OUTPUT);
}

static void aw_clear(SS_GSAutoWahFX *e) {
	ss_efx_mono_mix_clear(&e->mix);
	ss_efx_wah_clear(&e->wah);
	ss_gs_fo_clear(&e->lowS); ss_gs_fo_clear(&e->highS);
	ss_efx_mono_pan_clear(&e->pan);
}

static void aw_process(SS_InsertionProcessor *self,
                       const float *iL, const float *iR,
                       float *oL, float *oR,
                       float *oRev, float *oCho, float *oDel,
                       int start, int n) {
	SS_GSAutoWahFX *e = (SS_GSAutoWahFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		const double x = ss_efx_mono_mix_process(&e->mix, iL[i], iR[i]) * SS_EFX_MONO_INPUT;
		const double w = ss_efx_wah_process(&e->wah, x);
		const double s = ss_gs_fo_process(&e->highS, ss_gs_fo_process(&e->lowS, (float)w));
		ss_efx_mono_pan_process(&e->pan, s);
		const double ol = e->pan.left, or = e->pan.right;
		oL[start + i] = (float)((double)oL[start + i] + ol);
		oR[start + i] = (float)((double)oR[start + i] + or);
		const double mono = (ol + or) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void aw_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_GSAutoWahFX *e = (SS_GSAutoWahFX *)self;
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20 || v < 0 || v > 127) return;
	if((idx == 0 || idx == 6) && v > 1) return;
	e->parameters[idx] = (uint8_t)v;
	aw_update(e);
}

static void aw_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_GSAutoWahFX *e = (SS_GSAutoWahFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	aw_update(e);
}

static void aw_reset(SS_InsertionProcessor *self) {
	SS_GSAutoWahFX *e = (SS_GSAutoWahFX *)self;
	memcpy(e->parameters, AW_DEFAULTS, sizeof(AW_DEFAULTS));
	aw_clear(e);
	aw_update(e);
}

static void gaw_free(SS_InsertionProcessor *self) {
	SS_GSAutoWahFX *e = (SS_GSAutoWahFX *)self;
	ss_efx_mono_mix_free(&e->mix);
	ss_efx_mono_pan_free(&e->pan);
	free(e);
}

SS_InsertionProcessor *ss_insertion_auto_wah_create(uint32_t type, uint32_t sample_rate,
                                                    uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_GSAutoWahFX *e = (SS_GSAutoWahFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = aw_process;
	e->base.set_parameter = aw_set_param;
	e->base.set_control = aw_set_control;
	e->base.reset = aw_reset;
	e->base.free = gaw_free;
	e->sample_rate = (double)sample_rate;
	const double sr = (double)sample_rate;
	ss_efx_mono_mix_init(&e->mix, sr);
	ss_efx_wah_init(&e->wah, sr);
	ss_gs_fo_init(&e->lowS, sr); ss_gs_fo_init(&e->highS, sr);
	ss_efx_mono_pan_init(&e->pan, sr);
	aw_reset(&e->base);
	return &e->base;
}
