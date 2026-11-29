/**
 * phaser.c
 * Phaser (0x0120).
 *
 * Port of upstream effects/insertion/phaser.ts.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "../blocks/phaser.h"

/* ═══════════════════════════════════════════════════════════════════════════
 * 3.  Phaser (0x0120) — the legacy body below is kept for PhAutoWah, which
 *     embeds it; the standalone type uses the SC-VA model further down.
 * ═══════════════════════════════════════════════════════════════════════════ */


static void phaser_set_manual(SS_PhaserFX *p, double m) {
	if(m > 1000.0) {
		p->manual_offset = 600.0 * 1.5 * 4.0;
		p->manual = m;
	} else {
		p->manual_offset = 600.0;
		p->manual = m * 4.0;
	}
}

static void phaser_update_shelves(SS_PhaserFX *p) {
	ss_compute_shelf(&p->ls_c, p->low_gain, 200.0, p->sample_rate, 1);
	ss_compute_shelf(&p->hs_c, p->hi_gain, 4000.0, p->sample_rate, 0);
}

void ss_phaser_process(SS_InsertionProcessor *self,
                           const float *iL, const float *iR,
                           float *oL, float *oR,
                           float *oRev, float *oCho, float *oDel,
                           int start, int n) {
	SS_PhaserFX *p = (SS_PhaserFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	const double rate_inc = p->rate / p->sample_rate;
	const double fb = p->reso * 0.9;
	double phase = p->phase;
	double prevL = p->prev_l, prevR = p->prev_r;
	for(int i = 0; i < n; i++) {
		double sL = ss_apply_shelves(iL[i], &p->ls_c, &p->ls_l, &p->hs_c, &p->hs_l);
		double sR = ss_apply_shelves(iR[i], &p->ls_c, &p->ls_r, &p->hs_c, &p->hs_r);

		/* Triangle LFO (TS: 2*|phase-0.5|, lfoMul = 1 - depth*lfo) */
		const double lfo = 2.0 * fabs(phase - 0.5);
		if((phase += rate_inc) >= 1.0) phase -= 1.0;
		const double lfoMul = 1.0 - p->depth * lfo;
		const double fc = p->manual_offset + p->manual * lfoMul;

		double tanT = tan(M_PI * fc / p->sample_rate);
		double a = (1.0 - tanT) / (1.0 + tanT);
		if(a < -0.9999) a = -0.9999;
		if(a > 0.9999) a = 0.9999;

		double apL = sL + fb * prevL;
		double apR = sR + fb * prevR;
		for(int s = 0; s < SS_PHASER_STAGES; s++) {
			double outL = -a * apL + p->prev_in_l[s] + a * p->prev_out_l[s];
			p->prev_in_l[s] = (float)apL;
			p->prev_out_l[s] = (float)outL;
			apL = outL;
			double outR = -a * apR + p->prev_in_r[s] + a * p->prev_out_r[s];
			p->prev_in_r[s] = (float)apR;
			p->prev_out_r[s] = (float)outR;
			apR = outR;
		}
		prevL = apL;
		prevR = apR;

		const double outL = (sL + apL * p->mix) * p->level;
		const double outR = (sR + apR * p->mix) * p->level;
		oL[start + i] = (float)((double)oL[start + i] + outL);
		oR[start + i] = (float)((double)oR[start + i] + outR);
		const double mono = (outL + outR) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
	p->phase = phase;
	p->prev_l = prevL;
	p->prev_r = prevR;
}

void ss_phaser_set_param(SS_InsertionProcessor *self, int param, int v) {
	SS_PhaserFX *p = (SS_PhaserFX *)self;
	switch(param) {
		case 0x03:
			phaser_set_manual(p, ss_ivc_manual(v));
			break;
		case 0x04:
			p->rate = ss_ivc_rate1(v);
			break;
		case 0x05:
			p->depth = (double)v / 128.0;
			break;
		case 0x06:
			p->reso = (double)v / 127.0;
			break;
		case 0x07:
			p->mix = (double)v / 127.0;
			break;
		case 0x13:
			p->low_gain = (double)(v - 64);
			break;
		case 0x14:
			p->hi_gain = (double)(v - 64);
			break;
		case 0x16:
			p->level = (double)v / 127.0;
			break;
		default:
			break;
	}
	phaser_update_shelves(p);
}

void ss_phaser_reset(SS_InsertionProcessor *self) {
	SS_PhaserFX *p = (SS_PhaserFX *)self;
	p->phase = 0.35;
	phaser_set_manual(p, 620.0);
	p->rate = 0.85;
	p->depth = 64.0 / 128.0;
	p->reso = 16.0 / 127.0;
	p->mix = 1.0;
	p->low_gain = 0;
	p->hi_gain = 0;
	p->level = 104.0 / 127.0;
	p->prev_l = p->prev_r = 0;
	memset(p->prev_in_l, 0, sizeof(p->prev_in_l));
	memset(p->prev_out_l, 0, sizeof(p->prev_out_l));
	memset(p->prev_in_r, 0, sizeof(p->prev_in_r));
	memset(p->prev_out_r, 0, sizeof(p->prev_out_r));
	ss_biquad_zero(&p->ls_l);
	ss_biquad_zero(&p->ls_r);
	ss_biquad_zero(&p->hs_l);
	ss_biquad_zero(&p->hs_r);
	phaser_update_shelves(p);
}
static void phaser_free(SS_InsertionProcessor *self) {
	free(self);
}

void ss_phaser_init(SS_PhaserFX *e, uint32_t type, uint32_t sample_rate, bool owned) {
	e->base.type = type;
	e->base.send_level_to_reverb = owned ? 40.0 / 128.0 * 2.0 : 0.0;
	e->base.send_level_to_chorus = 0;
	e->base.send_level_to_delay = 0;
	e->base.process = ss_phaser_process;
	e->base.set_parameter = ss_phaser_set_param;
	e->base.reset = ss_phaser_reset;
	e->base.free = owned ? phaser_free : NULL;
	e->sample_rate = (double)sample_rate;
	ss_biquad_identity(&e->ls_c);
	ss_biquad_identity(&e->hs_c);
	ss_phaser_reset(&e->base);
}

/* ── Standalone Phaser: the Sound Canvas VA model ────────────────────────── */
/* Per channel phaser + dry -> EQ, one LFO for both channels. Parameters:
 * 1 manual, 2 rate (Rate1), 3 depth, 4 resonance, 5 mix, 17 low gain,
 * 18 high gain, 20 level. Control source 1 moves the manual, source 2 the
 * rate. Port of upstream effects/gs/implementation/dsp/effects/phaser.ts. */

#define PH_LOW_200 224.5
#define PH_HIGH_4K 3969.0

typedef struct {
	SS_InsertionProcessor base;
	double sample_rate;
	uint8_t parameters[20];
	int8_t control[2];
	SS_EFXPhaser phaser;
	SS_GSFirstOrder lowL, highL, lowR, highR;
	double wet, gain;
} SS_GSPhaserFX;

static const uint8_t PH_DEFAULTS[20] = {
	0x24, 0x10, 0x40, 0x10, 0x7f, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x00, 0x68
};

static int ph_controlled(const SS_GSPhaserFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void ph_update(SS_GSPhaserFX *e) {
	const uint8_t *p = e->parameters;
	ss_efx_phaser_set_manual(&e->phaser, ph_controlled(e, 0, 0));
	ss_efx_phaser_set_rate(&e->phaser, ss_efx_rate1(ph_controlled(e, 1, 1)));
	/* The depth word is the chorus swing in ms over 16. */
	ss_efx_phaser_set_depth(&e->phaser, ss_efx_modulation_depth(p[2]) / 16.0);
	ss_efx_phaser_set_resonance(&e->phaser, p[3]);
	/* The chain runs at 1/8 of the 127/128 input and comes out x8 the mix. */
	e->wet = ss_efx_level_gain(p[4]) * (127.0 / 128.0);
	const double lowGain = ss_efx_shelf_gain(p[16]);
	const double highGain = ss_efx_shelf_gain(p[17]);
	ss_gs_fo_low_shelf(&e->lowL, PH_LOW_200, lowGain);
	ss_gs_fo_high_shelf(&e->highL, PH_HIGH_4K, highGain);
	ss_gs_fo_low_shelf(&e->lowR, PH_LOW_200, lowGain);
	ss_gs_fo_high_shelf(&e->highR, PH_HIGH_4K, highGain);
	e->gain = ss_efx_level_gain(p[19]) * SS_EFX_STAGE_GAIN;
}

static void ph_clear(SS_GSPhaserFX *e) {
	ss_efx_phaser_clear(&e->phaser);
	ss_gs_fo_clear(&e->lowL); ss_gs_fo_clear(&e->highL);
	ss_gs_fo_clear(&e->lowR); ss_gs_fo_clear(&e->highR);
}

static void ph_process(SS_InsertionProcessor *self,
                       const float *iL, const float *iR,
                       float *oL, float *oR,
                       float *oRev, float *oCho, float *oDel,
                       int start, int n) {
	SS_GSPhaserFX *e = (SS_GSPhaserFX *)self;
	const double wet = e->wet, gain = e->gain;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		ss_efx_phaser_step(&e->phaser);
		const double l = iL[i], r = iR[i];
		const double ol = ss_gs_fo_process(&e->highL,
			ss_gs_fo_process(&e->lowL, (float)(l + wet * ss_efx_phaser_process(&e->phaser, 0, l)))) * gain;
		const double or = ss_gs_fo_process(&e->highR,
			ss_gs_fo_process(&e->lowR, (float)(r + wet * ss_efx_phaser_process(&e->phaser, 1, r)))) * gain;
		oL[start + i] = (float)((double)oL[start + i] + ol);
		oR[start + i] = (float)((double)oR[start + i] + or);
		const double mono = (ol + or) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void ph_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_GSPhaserFX *e = (SS_GSPhaserFX *)self;
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20 || v < 0 || v > 127) return;
	e->parameters[idx] = (uint8_t)v;
	ph_update(e);
}

static void ph_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_GSPhaserFX *e = (SS_GSPhaserFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	ph_update(e);
}

static void ph_reset(SS_InsertionProcessor *self) {
	SS_GSPhaserFX *e = (SS_GSPhaserFX *)self;
	memcpy(e->parameters, PH_DEFAULTS, sizeof(PH_DEFAULTS));
	ph_clear(e);
	ph_update(e);
}

static void ph_free(SS_InsertionProcessor *self) {
	SS_GSPhaserFX *e = (SS_GSPhaserFX *)self;
	ss_efx_phaser_free(&e->phaser);
	free(e);
}

SS_InsertionProcessor *ss_insertion_phaser_create(uint32_t type, uint32_t sample_rate,
                                                  uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_GSPhaserFX *e = (SS_GSPhaserFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = ph_process;
	e->base.set_parameter = ph_set_param;
	e->base.set_control = ph_set_control;
	e->base.reset = ph_reset;
	e->base.free = ph_free;
	e->sample_rate = (double)sample_rate;
	const double sr = (double)sample_rate;
	ss_efx_phaser_init(&e->phaser, sr);
	ss_gs_fo_init(&e->lowL, sr); ss_gs_fo_init(&e->highL, sr);
	ss_gs_fo_init(&e->lowR, sr); ss_gs_fo_init(&e->highR, sr);
	ph_reset(&e->base);
	return &e->base;
}
