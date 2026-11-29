/**
 * rhodes_multi.c
 * Rhodes Multi (0x0406) — the Sound Canvas VA model. Port of upstream
 * effects/gs/implementation/dsp/effects/rhodes_multi.ts: per channel
 * `enhancer -> + phaser -> + chorus/flanger -> tremolo/auto pan`. The
 * phaser and the chorus/flanger run on the mono sum of both channels and
 * add their wet signal to each.
 *
 * The shared stage reads the left input one 32 kHz sample late and writes
 * the right output one sample late, on both hardware units, so the whole
 * chain runs on the skewed inputs of the MonoMix and the right output lags
 * (the phaser notches of the two outputs split).  Parameters: 1 enhancer
 * sensitivity, 2 enhancer mix, 3 phaser manual, 4 rate (Rate2 column),
 * 5 depth, 6 resonance, 7 mix, 8 chorus or flanger, 9 its low pass (Cut
 * column, 120-127 off), 10 pre delay, 11 rate (Rate2), 12 depth,
 * 13 flanger feedback, 14 level, 15 tremolo or auto pan, 16 wave,
 * 17 rate (Rate2), 18 depth, 19 switch, 20 level. EFX control source 1
 * moves the tremolo rate, source 2 its depth.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "../blocks/enhancer.h"
#include "../blocks/first_order_filter.h"
#include "../blocks/lfo.h"
#include "../blocks/modulated_delay.h"
#include "../blocks/tremolo.h"
#include "multi_effect.h"

/* The input gain of each channel (the enhancer's) and the chorus stage's dry
 * gain, both a plain 127/128. */
#define INPUT_GAIN (127.0 / 128.0)
#define CHORUS_DRY (127.0 / 128.0)

typedef struct {
	SS_GSMultiFX base;
	SS_EFXEnhancer enhancerL, enhancerR;
	SS_EFXMultiPhaser phaser;
	SS_GSLfo lfo;
	SS_GSModulatedDelay chorus;
	SS_GSFirstOrder dcBlockerL, dcBlockerR;
	SS_EFXTremolo tremolo;
	double chorusWet;
	bool tremoloOn;
} SS_RhodesMultiFX;

static const uint8_t RHODES_MULTI_DEFAULTS[20] = {
	0x40, 0x40, 0x24, 0x10, 0x20, 0x10, 0x40, 0x00, 0x7f, 0x0a,
	0x08, 0x40, 0x68, 0x7f, 0x01, 0x02, 0x3c, 0x40, 0x01, 0x7f
};

/* The chorus switch, the tremolo switch, its wave (0-4) and its switch are
 * limited. */
static const uint8_t RHODES_MULTI_LIMITS[20] = {
	127, 127, 127, 127, 127, 127, 127, 1, 127, 127,
	127, 127, 127, 127, 1, 4, 127, 127, 1, 127
};

static void rh_clear(SS_RhodesMultiFX *e) {
	ss_efx_mono_mix_clear(&e->base.mix);
	ss_efx_lag_clear(&e->base.lag);
	ss_efx_enhancer_clear(&e->enhancerL);
	ss_efx_enhancer_clear(&e->enhancerR);
	ss_efx_multi_phaser_clear(&e->phaser);
	ss_gs_lfo_clear(&e->lfo);
	ss_gs_mod_delay_clear(&e->chorus);
	ss_gs_fo_clear(&e->dcBlockerL);
	ss_gs_fo_clear(&e->dcBlockerR);
	ss_efx_tremolo_clear(&e->tremolo);
}

static void rh_update(SS_RhodesMultiFX *e) {
	const uint8_t *p = e->base.parameters;
	/* The sensitivity is 0 dB at 16 and grows linearly, the mix follows the
	 * level curve. */
	const double sensitivity = (p[0] < 1 ? 1 : p[0]) / 16.0;
	ss_efx_enhancer_set(&e->enhancerL, sensitivity, ss_efx_level_gain(p[1]));
	ss_efx_enhancer_set(&e->enhancerR, sensitivity, ss_efx_level_gain(p[1]));

	ss_efx_multi_phaser_update(&e->phaser, p[2], p[3], p[4], p[5], p[6]);

	const bool flanger = p[7] == 1;
	ss_gs_mod_delay_set_curve(&e->chorus, flanger);
	for(int read = 0; read < 2; read++) {
		ss_gs_mod_delay_set_pre_delay(&e->chorus, read, ss_efx_pre_delay(p[9]));
		ss_gs_mod_delay_set_depth(&e->chorus, read, ss_efx_modulation_depth(p[11]));
	}
	/* The chorus reads are half a cycle apart, the flanger's together. */
	ss_gs_mod_delay_set_phase(&e->chorus, 1, flanger ? 0 : 180);
	ss_gs_mod_delay_set_feedback(&e->chorus, flanger ? ss_efx_feedback_gain(p[12]) : 0);
	/* The tone filter's low pass, 120-127 is off (a plain 127/128, the
	 * filter's full gain byte). */
	if(p[8] >= 120) ss_gs_fo_gain(&e->chorus.tone, 127.0 / 128.0);
	else ss_gs_fo_tone(&e->chorus.tone, false, ss_efx_cutoff(p[8]), 1);
	ss_gs_lfo_set_rate(&e->lfo, ss_efx_rate2(p[10]));
	e->chorusWet = ss_efx_level_gain(p[13]);

	e->tremoloOn = p[18] == 1;
	ss_efx_tremolo_set_pan(&e->tremolo, p[14] == 1);
	ss_efx_tremolo_set_wave(&e->tremolo, p[15]);
	ss_efx_tremolo_set_rate(&e->tremolo, ss_efx_rate2(ss_efx_multi_controlled(&e->base, 0, 16)));
	ss_efx_tremolo_set_depth(&e->tremolo, ss_efx_level_gain(ss_efx_multi_controlled(&e->base, 1, 17)));

	e->base.gain = ss_efx_level_gain(p[19]) * SS_EFX_STAGE_GAIN;
}

static void rh_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_RhodesMultiFX *e = (SS_RhodesMultiFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		ss_efx_mono_mix_process(&e->base.mix, iL[i], iR[i]);
		double l = ss_efx_enhancer_process(&e->enhancerL, e->base.mix.skewed_left * INPUT_GAIN);
		double r = ss_efx_enhancer_process(&e->enhancerR, e->base.mix.skewed_right * INPUT_GAIN);

		ss_efx_multi_phaser_process(&e->phaser, l, r);
		l = e->phaser.left;
		r = e->phaser.right;

		ss_gs_mod_delay_process(&e->chorus,
			0.5 * (l + r) * SS_EFX_LINE_INPUT, ss_gs_lfo_process(&e->lfo));
		l = CHORUS_DRY * l + e->chorusWet * e->chorus.output[0];
		r = CHORUS_DRY * r + e->chorusWet * e->chorus.output[1];

		l = ss_gs_fo_process(&e->dcBlockerL, (float)l);
		r = ss_gs_fo_process(&e->dcBlockerR, (float)r);
		/* The LFO runs with the switch off too. */
		ss_efx_tremolo_process(&e->tremolo);
		if(e->tremoloOn) {
			l *= e->tremolo.left;
			r *= e->tremolo.right;
		}
		const double ol = l * e->base.gain;
		const double or_ = ss_efx_lag_process(&e->base.lag, r * e->base.gain);
		oL[start + i] = (float)ol;
		oR[start + i] = (float)or_;
		const double mono = (ol + or_) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void rh_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_RhodesMultiFX *e = (SS_RhodesMultiFX *)self;
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v > RHODES_MULTI_LIMITS[idx]) return;
	e->base.parameters[idx] = (uint8_t)v;
	rh_update(e);
}

static void rh_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_RhodesMultiFX *e = (SS_RhodesMultiFX *)self;
	ss_efx_multi_set_control(&e->base, offset1, offset2);
	rh_update(e);
}

static void rh_reset(SS_InsertionProcessor *self) {
	SS_RhodesMultiFX *e = (SS_RhodesMultiFX *)self;
	memcpy(e->base.parameters, RHODES_MULTI_DEFAULTS, 20);
	rh_clear(e);
	rh_update(e);
}

static void rh_free(SS_InsertionProcessor *self) {
	SS_RhodesMultiFX *e = (SS_RhodesMultiFX *)self;
	ss_efx_multi_phaser_free(&e->phaser);
	ss_gs_mod_delay_free(&e->chorus);
	ss_efx_multi_free(&e->base);
	free(e);
}

SS_InsertionProcessor *ss_insertion_rhodes_multi_create(uint32_t type,
	uint32_t sample_rate, uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_RhodesMultiFX *e = (SS_RhodesMultiFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	const double sr = (double)sample_rate;
	ss_efx_multi_init(&e->base, type, sr, RHODES_MULTI_DEFAULTS);
	e->base.base.process = rh_process;
	e->base.base.set_parameter = rh_set_param;
	e->base.base.set_control = rh_set_control;
	e->base.base.reset = rh_reset;
	e->base.base.free = rh_free;
	ss_efx_enhancer_init(&e->enhancerL, sr);
	ss_efx_enhancer_init(&e->enhancerR, sr);
	ss_efx_multi_phaser_init(&e->phaser, sr);
	ss_gs_lfo_init(&e->lfo, sr);
	ss_gs_mod_delay_init(&e->chorus, sr, 101.0 + SS_EFX_SWING_MS, 2);
	ss_gs_fo_init(&e->dcBlockerL, sr);
	ss_gs_fo_highpass(&e->dcBlockerL, SS_GS_DC_BLOCKER_HZ);
	ss_gs_fo_init(&e->dcBlockerR, sr);
	ss_gs_fo_highpass(&e->dcBlockerR, SS_GS_DC_BLOCKER_HZ);
	ss_efx_tremolo_init(&e->tremolo, sr);
	e->base.base.reset(&e->base.base);
	return &e->base.base;
}
