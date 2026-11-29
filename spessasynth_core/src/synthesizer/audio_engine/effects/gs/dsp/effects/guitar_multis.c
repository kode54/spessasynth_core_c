/**
 * guitar_multis.c
 * GTR Multi 1 (0x0400), GTR Multi 2 (0x0401) and GTR Multi 3 (0x0402) — the
 * Sound Canvas VA models. Port of upstream
 * effects/gs/implementation/dsp/effects/guitar_multis.ts:
 *
 * 0x0400: `L+R -> compressor -> overdrive/distortion -> 2-band EQ -> amp
 * simulator -> chorus/flanger -> delay`. Parameters: 1-4 compressor sustain,
 * attack (the manuals swap these two names), level and switch, 5 drive type
 * (OD, DS), 6 drive, 7 amp type, 8 amp switch, 9 low gain, 10 high gain,
 * 11 drive switch, 12 chorus or flanger, 13 rate (Rate2 column), 14 depth,
 * 15 flanger feedback, 16 chorus level, 17 delay time (Dly4 column),
 * 18 feedback, 19 delay level, 20 level. EFX control source 1 moves the
 * drive, source 2 the delay level.
 *
 * 0x0401: `L+R -> compressor -> overdrive/distortion -> amp simulator ->
 * 3-band EQ -> chorus/flanger`, no delay. Parameters 1-9 as above with 9 the
 * drive switch, then 10 low gain, 11-13 mid frequency, Q and gain,
 * 14 high gain, 15 chorus or flanger, 16 rate (Rate2), 17 depth, 18 flanger
 * feedback, 19 chorus level, 20 level. Source 1 moves the drive, source 2
 * the chorus level.
 *
 * 0x0402: like 0x0400 with the compressor replaced by the Auto Wah's filter
 * at its Manual (no LFO, no envelope follower): 1 wah filter type (LPF,
 * BPF), 2 manual, 3 peak, 4 wah switch, then parameters 5-20 as in 0x0400.
 * Source 1 moves the wah manual, source 2 the drive.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "../blocks/drive.h"
#include "../blocks/wah.h"
#include "multi_effect.h"

/* The drive section bypass of GTR Multi 1 and 3: the drive's DC blocker,
 * without the 127/128 that GTR Multi 2's has. */
#define BYPASS_GAIN (128.0 / 127.0)
/* The chain goes into the chorus/flanger at the center pan's gain. */
#define CHAIN_GAIN ss_efx_pan_left(64)

/* ── GTR Multi 1 and 3: front section, drive, chorus/flanger, delay ────── */

typedef struct {
	SS_GSMultiFX base;
	SS_EFXMultiDrive drive;
	SS_EFXMultiModulation modulation;
	SS_EFXMultiDelay delay;
	/* GTR Multi 1 runs the compressor in front, GTR Multi 3 the wah (whose
	 * switch bypasses it). */
	SS_EFXMultiCompressor compressor;
	SS_EFXWah wah;
	bool useWah;
	bool wahOn;
} SS_GuitarDelayMultiFX;

static const uint8_t GTR_MULTI_1_DEFAULTS[20] = {
	0x64, 0x50, 0x64, 0x01, 0x00, 0x50, 0x00, 0x01, 0x45, 0x4a,
	0x01, 0x00, 0x08, 0x1e, 0x66, 0x28, 0x3c, 0x22, 0x0f, 0x6e
};
static const uint8_t GTR_MULTI_3_DEFAULTS[20] = {
	0x01, 0x3c, 0x0a, 0x01, 0x01, 0x50, 0x02, 0x01, 0x40, 0x40,
	0x01, 0x00, 0x08, 0x00, 0x59, 0x32, 0x20, 0x40, 0x1e, 0x58
};

static const uint8_t GTR_MULTI_1_LIMITS[20] = {
	127, 127, 127, 1, 1, 127, 3, 1, 127, 127,
	1, 1, 127, 127, 127, 127, 127, 127, 127, 127
};
static const uint8_t GTR_MULTI_3_LIMITS[20] = {
	1, 127, 127, 1, 1, 127, 3, 1, 127, 127,
	1, 1, 127, 127, 127, 127, 127, 127, 127, 127
};

static void gm_clear(SS_GuitarDelayMultiFX *e) {
	ss_efx_mono_mix_clear(&e->base.mix);
	ss_efx_lag_clear(&e->base.lag);
	ss_efx_multi_compressor_clear(&e->compressor);
	ss_efx_wah_clear(&e->wah);
	ss_efx_multi_drive_clear(&e->drive);
	ss_efx_multi_modulation_clear(&e->modulation);
	ss_efx_multi_delay_clear(&e->delay);
}

/** Applies the drive, chorus/flanger and delay (parameters 5-20).
 *  @param drive The drive, with its control offset.
 *  @param delayLevel The delay level, with its control offset. */
static void gm_update_chain(SS_GuitarDelayMultiFX *e, int drive, int delayLevel) {
	const uint8_t *p = e->base.parameters;
	/* The drive switch bypasses the EQ and the amp too. */
	ss_efx_multi_drive_update(&e->drive, p[4] == 1, drive, p[6], p[7] == 1, p[10] == 1);
	ss_efx_multi_drive_set_shelves(&e->drive, p[8], p[9]);
	ss_efx_multi_modulation_update(&e->modulation, p[11] == 1, p[12], p[13], p[14], p[15]);
	ss_efx_multi_delay_update(&e->delay, p[16], p[17], delayLevel, 127);
	e->base.gain = ss_efx_level_gain(p[19]) * SS_EFX_STAGE_OUTPUT;
}

static void gm_update(SS_GuitarDelayMultiFX *e) {
	if(e->useWah) {
		const uint8_t *p = e->base.parameters;
		ss_efx_wah_set_filter_type(&e->wah, p[0] == 1);
		ss_efx_wah_set_manual(&e->wah, ss_efx_level_gain(ss_efx_multi_controlled(&e->base, 0, 1)));
		ss_efx_wah_set_peak(&e->wah, p[2]);
		e->wahOn = p[3] == 1;
		gm_update_chain(e, ss_efx_multi_controlled(&e->base, 1, 5), p[18]);
	} else {
		ss_efx_multi_compressor_update(&e->compressor, e->base.parameters);
		gm_update_chain(e, ss_efx_multi_controlled(&e->base, 0, 5),
			ss_efx_multi_controlled(&e->base, 1, 18));
	}
}

static void gm_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_GuitarDelayMultiFX *e = (SS_GuitarDelayMultiFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		double x = ss_efx_mono_mix_process(&e->base.mix, iL[i], iR[i]) * SS_EFX_MONO_INPUT;
		if(e->useWah) {
			/* The wah runs when it is switched off too. */
			const double w = ss_efx_wah_process(&e->wah, x) * SS_EFX_MULTI_WAH_GAIN;
			if(e->wahOn) x = w;
		} else {
			x = ss_efx_multi_compressor_process(&e->compressor, x);
		}
		ss_efx_multi_modulation_process(&e->modulation,
			ss_efx_multi_drive_process(&e->drive, x) * CHAIN_GAIN);
		ss_efx_multi_delay_process(&e->delay, e->modulation.left, e->modulation.right);
		const double ol = e->delay.left * e->base.gain;
		const double or_ = ss_efx_lag_process(&e->base.lag, e->delay.right * e->base.gain);
		oL[start + i] = (float)ol;
		oR[start + i] = (float)or_;
		/* The sends take the processed output, mono. */
		const double mono = (ol + or_) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void gm_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_GuitarDelayMultiFX *e = (SS_GuitarDelayMultiFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	const uint8_t *limits = e->useWah ? GTR_MULTI_3_LIMITS : GTR_MULTI_1_LIMITS;
	if(idx < 0 || idx >= 20) return;
	/* Like the hardware, a value outside the type's range is ignored. */
	if(v < 0 || v > limits[idx]) return;
	e->base.parameters[idx] = (uint8_t)v;
	gm_update(e);
}

static void gm_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_GuitarDelayMultiFX *e = (SS_GuitarDelayMultiFX *)self;
	ss_efx_multi_set_control(&e->base, offset1, offset2);
	gm_update(e);
}

static void gm_reset(SS_InsertionProcessor *self) {
	SS_GuitarDelayMultiFX *e = (SS_GuitarDelayMultiFX *)self;
	memcpy(e->base.parameters,
		e->useWah ? GTR_MULTI_3_DEFAULTS : GTR_MULTI_1_DEFAULTS, 20);
	gm_clear(e);
	gm_update(e);
}

static void gm_free(SS_InsertionProcessor *self) {
	SS_GuitarDelayMultiFX *e = (SS_GuitarDelayMultiFX *)self;
	ss_efx_multi_drive_free(&e->drive);
	ss_efx_multi_modulation_free(&e->modulation);
	ss_efx_multi_delay_free(&e->delay);
	ss_efx_multi_free(&e->base);
	free(e);
}

static SS_InsertionProcessor *gm_delay_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_GuitarDelayMultiFX *e = (SS_GuitarDelayMultiFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->useWah = (type == 0x0402);
	const double sr = (double)sample_rate;
	ss_efx_multi_init(&e->base, type, sr,
		e->useWah ? GTR_MULTI_3_DEFAULTS : GTR_MULTI_1_DEFAULTS);
	e->base.base.process = gm_process;
	e->base.base.set_parameter = gm_set_param;
	e->base.base.set_control = gm_set_control;
	e->base.base.reset = gm_reset;
	e->base.base.free = gm_free;
	ss_efx_multi_drive_init(&e->drive, sr,
		&SS_EFX_DRIVE_GUITAR_OVERDRIVE, &SS_EFX_DRIVE_GUITAR_DISTORTION_HP,
		BYPASS_GAIN, true, false);
	ss_efx_multi_compressor_init(&e->compressor, sr, 0.001);
	ss_efx_wah_init(&e->wah, sr);
	ss_efx_wah_set_envelope(&e->wah, false);
	ss_efx_wah_set_polarity(&e->wah, true);
	ss_efx_wah_set_depth(&e->wah, 0);
	ss_efx_multi_modulation_init(&e->modulation, sr);
	ss_efx_multi_delay_init(&e->delay, sr);
	e->base.base.reset(&e->base.base);
	return &e->base.base;
}

SS_InsertionProcessor *ss_insertion_guitar_multi_1_create(uint32_t type,
	uint32_t sample_rate, uint32_t max_buf_size) {
	return gm_delay_create(type, sample_rate, max_buf_size);
}

SS_InsertionProcessor *ss_insertion_guitar_multi_3_create(uint32_t type,
	uint32_t sample_rate, uint32_t max_buf_size) {
	return gm_delay_create(type, sample_rate, max_buf_size);
}

/* ── GTR Multi 2: compressor, drive, amp, 3-band EQ, chorus/flanger ────── */

typedef struct {
	SS_GSMultiFX base;
	SS_EFXMultiCompressor compressor;
	SS_EFXMultiDrive drive;
	SS_EFXMultiEQ eq;
	SS_EFXMultiModulation modulation;
} SS_GuitarEQMultiFX;

static const uint8_t GTR_MULTI_2_DEFAULTS[20] = {
	0x46, 0x7f, 0x5a, 0x01, 0x00, 0x50, 0x02, 0x01, 0x01, 0x4c,
	0x38, 0x02, 0x45, 0x36, 0x00, 0x08, 0x60, 0x66, 0x00, 0x50
};

/* The switches (compressor, drive type, amp type, drive switch, chorus,
 * level switch), the amp type 0-3 and the mid Q 0-4 are limited. */
static const uint8_t GTR_MULTI_2_LIMITS[20] = {
	127, 127, 127, 1, 1, 127, 3, 1, 1, 127,
	127, 4, 127, 127, 1, 127, 127, 127, 127, 127
};

static void geq_clear(SS_GuitarEQMultiFX *e) {
	ss_efx_mono_mix_clear(&e->base.mix);
	ss_efx_lag_clear(&e->base.lag);
	ss_efx_multi_compressor_clear(&e->compressor);
	ss_efx_multi_drive_clear(&e->drive);
	ss_efx_multi_eq_clear(&e->eq);
	ss_efx_multi_modulation_clear(&e->modulation);
}

static void geq_update(SS_GuitarEQMultiFX *e) {
	const uint8_t *p = e->base.parameters;
	ss_efx_multi_compressor_update(&e->compressor, p);
	ss_efx_multi_drive_update(&e->drive, p[4] == 1,
		ss_efx_multi_controlled(&e->base, 0, 5), p[6], p[7] == 1, p[8] == 1);
	ss_efx_multi_eq_set_shelves(&e->eq, p[9], p[13]);
	ss_efx_multi_eq_set_mid(&e->eq, p[10], p[11], p[12]);
	ss_efx_multi_modulation_update(&e->modulation, p[14] == 1, p[15], p[16], p[17],
		ss_efx_multi_controlled(&e->base, 1, 18));
	e->base.gain = ss_efx_level_gain(p[19]) * SS_EFX_STAGE_OUTPUT;
}

static void geq_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_GuitarEQMultiFX *e = (SS_GuitarEQMultiFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		const double x = ss_efx_multi_compressor_process(&e->compressor,
			ss_efx_mono_mix_process(&e->base.mix, iL[i], iR[i]) * SS_EFX_MONO_INPUT);
		/* The drive switch bypasses the amp too. */
		ss_efx_multi_modulation_process(&e->modulation,
			ss_efx_multi_eq_process(&e->eq,
				ss_efx_multi_drive_process(&e->drive, x)) * CHAIN_GAIN);
		const double ol = e->modulation.left * e->base.gain;
		const double or_ = ss_efx_lag_process(&e->base.lag, e->modulation.right * e->base.gain);
		oL[start + i] = (float)ol;
		oR[start + i] = (float)or_;
		const double mono = (ol + or_) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void geq_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_GuitarEQMultiFX *e = (SS_GuitarEQMultiFX *)self;
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v > GTR_MULTI_2_LIMITS[idx]) return;
	e->base.parameters[idx] = (uint8_t)v;
	geq_update(e);
}

static void geq_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_GuitarEQMultiFX *e = (SS_GuitarEQMultiFX *)self;
	ss_efx_multi_set_control(&e->base, offset1, offset2);
	geq_update(e);
}

static void geq_reset(SS_InsertionProcessor *self) {
	SS_GuitarEQMultiFX *e = (SS_GuitarEQMultiFX *)self;
	memcpy(e->base.parameters, GTR_MULTI_2_DEFAULTS, 20);
	geq_clear(e);
	geq_update(e);
}

static void geq_free(SS_InsertionProcessor *self) {
	SS_GuitarEQMultiFX *e = (SS_GuitarEQMultiFX *)self;
	ss_efx_multi_drive_free(&e->drive);
	ss_efx_multi_modulation_free(&e->modulation);
	ss_efx_multi_free(&e->base);
	free(e);
}

SS_InsertionProcessor *ss_insertion_guitar_multi_2_create(uint32_t type,
	uint32_t sample_rate, uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_GuitarEQMultiFX *e = (SS_GuitarEQMultiFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	const double sr = (double)sample_rate;
	ss_efx_multi_init(&e->base, type, sr, GTR_MULTI_2_DEFAULTS);
	e->base.base.process = geq_process;
	e->base.base.set_parameter = geq_set_param;
	e->base.base.set_control = geq_set_control;
	e->base.base.reset = geq_reset;
	e->base.base.free = geq_free;
	ss_efx_multi_compressor_init(&e->compressor, sr, 0.001);
	ss_efx_multi_drive_init(&e->drive, sr,
		&SS_EFX_DRIVE_GUITAR_OVERDRIVE, &SS_EFX_DRIVE_GUITAR_DISTORTION_HP,
		1.0, false, false);
	ss_efx_multi_eq_init(&e->eq, sr);
	ss_efx_multi_modulation_init(&e->modulation, sr);
	e->base.base.reset(&e->base.base);
	return &e->base.base;
}
