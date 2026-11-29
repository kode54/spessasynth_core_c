/**
 * keyboard_multi.c
 * Keyboard Multi (0x0500) — the Sound Canvas VA model. Port of upstream
 * effects/gs/implementation/dsp/effects/keyboard_multi.ts: per channel
 * `ring modulator -> 3-band EQ`, then the pitch shifter, the phaser and the
 * delay, each on the mono sum of both channels with its wet signal added to
 * each.
 *
 * Like the Rhodes Multi, the whole chain runs on the skewed inputs of a
 * MonoMix and the right output lags.
 *
 * After a type select the right channel's mid band boosts four times as much
 * as the left (its first coefficient's scale bit is set): +12.3 dB instead
 * of the default +5 dB at 200 Hz. The SC-88Pro has it too, and at 200 Hz it
 * even keeps it after mid band changes (not modeled). SC-VA rewrites the
 * band with any mid band change, so does this.
 * Parameters: 1 ring modulator frequency, 2 its balance, 3 low gain,
 * 4 mid frequency (EQ column), 5 mid Q, 6 mid gain, 7 high gain,
 * 8 pitch coarse (40-76), 9 fine, 10 mode, 11 pitch balance,
 * 12 phaser manual, 13 rate (Rate2 column), 14 depth, 15 resonance,
 * 16 mix, 17 delay time (Dly4 column), 18 feedback, 19 delay level,
 * 20 level. EFX control source 1 moves the ring modulator frequency,
 * source 2 its balance.
 */

#include <math.h>

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "../peaking_table.h"
#include "../blocks/pitch_shifter.h"
#include "../blocks/ring_modulator.h"
#include "multi_effect.h"

/* The input gain of each channel, and the pitch shifter's input, a full
 * 7 bit gain byte (both 127/128). */
#define INPUT_GAIN (127.0 / 128.0)
#define SHIFTER_INPUT (127.0 / 128.0)
/* The shifted voice goes into both channels at the center pan's gain. */
#define PITCH_GAIN ss_efx_pan_left(64)

/* The hardware's rate, for the ring carrier's one-sample phase head start. */
#define HARDWARE_RATE 32000.0

typedef struct {
	SS_GSMultiFX base;
	SS_EFXRingMod ring;
	SS_EFXMultiEQ eqL, eqR;
	SS_GSPitchShifter shifter;
	SS_EFXMultiPhaser phaser;
	SS_EFXMultiDelay delay;
	/* The right mid band as after a type select (until a mid band parameter
	 * changes). */
	bool presetBand;
	double ringDry, ringWet, pitchDry, pitchWet;
} SS_KeyboardMultiFX;

static const uint8_t KEYBOARD_MULTI_DEFAULTS[20] = {
	0x32, 0x14, 0x43, 0x00, 0x02, 0x45, 0x3d, 0x47, 0x40, 0x00,
	0x27, 0x24, 0x08, 0x5a, 0x50, 0x4b, 0x14, 0x40, 0x28, 0x60
};

/* The mid Q 0-4, the mode 0-4; the coarse pitch is 40-76 (-24 to +12
 * semitones). */
static const uint8_t KEYBOARD_MULTI_LIMITS[20] = {
	127, 127, 127, 127, 4, 127, 127, 76, 127, 4,
	127, 127, 127, 127, 127, 127, 127, 127, 127, 127
};
static const uint8_t KEYBOARD_MULTI_MINIMUMS[20] = {
	0, 0, 0, 0, 0, 0, 0, 40, 0, 0,
	0, 0, 0, 0, 0, 0, 0, 0, 0, 0
};

static void km_clear(SS_KeyboardMultiFX *e) {
	ss_efx_mono_mix_clear(&e->base.mix);
	ss_efx_lag_clear(&e->base.lag);
	ss_efx_ring_mod_clear(&e->ring);
	ss_efx_multi_eq_clear(&e->eqL);
	ss_efx_multi_eq_clear(&e->eqR);
	ss_gs_pitch_shifter_clear(&e->shifter);
	ss_efx_multi_phaser_clear(&e->phaser);
	ss_efx_multi_delay_clear(&e->delay);
}

static void km_update(SS_KeyboardMultiFX *e) {
	const uint8_t *p = e->base.parameters;
	ss_efx_ring_mod_set_frequency(&e->ring,
		ss_efx_ring_frequency(ss_efx_multi_controlled(&e->base, 0, 0)));
	const int balance = ss_efx_multi_controlled(&e->base, 1, 1);
	e->ringDry = ss_efx_balance_dry(balance);
	e->ringWet = ss_efx_balance_wet(balance);

	ss_efx_multi_eq_set_shelves(&e->eqL, p[2], p[6]);
	ss_efx_multi_eq_set_shelves(&e->eqR, p[2], p[6]);
	ss_efx_multi_eq_set_mid(&e->eqL, p[3], p[4], p[5]);
	if(e->presetBand) {
		/* Four times the boost: the peaking section is 1 + (G - 1) x band
		 * pass. */
		const int entry = (((p[3] >> 3) * 5 + p[4]) * 25 + ss_efx_peaking_gain(p[5])) * 3;
		const double boost = 1 + 4 * (pow(10, PEAKING_TABLE[entry + 2] / 20) - 1);
		ss_efx_peaking_set(&e->eqR.mid, PEAKING_TABLE[entry],
			PEAKING_TABLE[entry + 1], 20 * log10(boost));
	} else {
		ss_efx_multi_eq_set_mid(&e->eqR, p[3], p[4], p[5]);
	}

	ss_gs_pitch_shifter_set_voice(&e->shifter, 0,
		ss_efx_pitch_ratio(p[7], p[8]), ss_efx_pitch_window(p[9]));
	e->pitchDry = ss_efx_balance_dry(p[10]);
	e->pitchWet = ss_efx_balance_wet(p[10]) * PITCH_GAIN;

	ss_efx_multi_phaser_update(&e->phaser, p[11], p[12], p[13], p[14], p[15]);
	ss_efx_multi_delay_update(&e->delay, p[16], p[17], p[18], 127);

	e->base.gain = ss_efx_level_gain(p[19]) * SS_EFX_STAGE_GAIN;
}

static void km_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_KeyboardMultiFX *e = (SS_KeyboardMultiFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		ss_efx_mono_mix_process(&e->base.mix, iL[i], iR[i]);
		double l = e->base.mix.skewed_left * INPUT_GAIN;
		double r = e->base.mix.skewed_right * INPUT_GAIN;

		ss_efx_ring_mod_process(&e->ring);
		const double ringGain = e->ringDry + e->ringWet * e->ring.carrier;
		l = ss_efx_multi_eq_process(&e->eqL, l * ringGain);
		r = ss_efx_multi_eq_process(&e->eqR, r * ringGain);

		ss_gs_pitch_shifter_process(&e->shifter, 0.5 * (l + r) * SHIFTER_INPUT);
		const double shifted = e->pitchWet * e->shifter.output[0];
		l = e->pitchDry * l + shifted;
		r = e->pitchDry * r + shifted;

		ss_efx_multi_phaser_process(&e->phaser, l, r);
		ss_efx_multi_delay_process(&e->delay, e->phaser.left, e->phaser.right);
		const double ol = e->delay.left * e->base.gain;
		const double or_ = ss_efx_lag_process(&e->base.lag, e->delay.right * e->base.gain);
		oL[start + i] = (float)ol;
		oR[start + i] = (float)or_;
		const double mono = (ol + or_) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void km_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_KeyboardMultiFX *e = (SS_KeyboardMultiFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	/* Like SC-VA, any change of the mid band writes both bands, even a value
	 * the hardware would reject on the way in. */
	if(idx >= 3 && idx <= 5 && v != (int)e->base.parameters[idx]
		&& (idx != 4 || v <= 4)) e->presetBand = false;
	if(idx < 0 || idx >= 20) return;
	/* Like the hardware, a value outside the type's range is ignored. */
	if(v > KEYBOARD_MULTI_LIMITS[idx] || v < KEYBOARD_MULTI_MINIMUMS[idx]) return;
	e->base.parameters[idx] = (uint8_t)v;
	km_update(e);
}

static void km_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_KeyboardMultiFX *e = (SS_KeyboardMultiFX *)self;
	ss_efx_multi_set_control(&e->base, offset1, offset2);
	km_update(e);
}

static void km_reset(SS_InsertionProcessor *self) {
	SS_KeyboardMultiFX *e = (SS_KeyboardMultiFX *)self;
	/* A type select restores the boosted right band. */
	e->presetBand = true;
	memcpy(e->base.parameters, KEYBOARD_MULTI_DEFAULTS, 20);
	km_clear(e);
	km_update(e);
}

static void km_free(SS_InsertionProcessor *self) {
	SS_KeyboardMultiFX *e = (SS_KeyboardMultiFX *)self;
	ss_gs_pitch_shifter_free(&e->shifter);
	ss_efx_multi_phaser_free(&e->phaser);
	ss_efx_multi_delay_free(&e->delay);
	ss_efx_multi_free(&e->base);
	free(e);
}

SS_InsertionProcessor *ss_insertion_keyboard_multi_create(uint32_t type,
	uint32_t sample_rate, uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_KeyboardMultiFX *e = (SS_KeyboardMultiFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	const double sr = (double)sample_rate;
	ss_efx_multi_init(&e->base, type, sr, KEYBOARD_MULTI_DEFAULTS);
	e->base.base.process = km_process;
	e->base.base.set_parameter = km_set_param;
	e->base.base.set_control = km_set_control;
	e->base.base.reset = km_reset;
	e->base.base.free = km_free;
	ss_efx_ring_mod_init(&e->ring, sr);
	/* The hardware steps the carrier's phase once before its first sample
	 * (one 32 kHz step). */
	ss_efx_ring_mod_set_start_delay(&e->ring, 1.0 - sr / HARDWARE_RATE);
	ss_efx_multi_eq_init(&e->eqL, sr);
	ss_efx_multi_eq_init(&e->eqR, sr);
	ss_gs_pitch_shifter_init(&e->shifter, sr, 1);
	ss_efx_multi_phaser_init(&e->phaser, sr);
	ss_efx_multi_delay_init(&e->delay, sr);
	e->base.base.reset(&e->base.base);
	return &e->base.base;
}
