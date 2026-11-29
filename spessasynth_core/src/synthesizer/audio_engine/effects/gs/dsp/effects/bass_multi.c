/**
 * bass_multi.c
 * Bass Multi (0x0405) — the Sound Canvas VA model. Port of upstream
 * effects/gs/implementation/dsp/effects/bass_multi.ts: like GTR Multi 2,
 * `L+R -> compressor -> bass overdrive/distortion -> bass amp simulator ->
 * 3-band EQ -> chorus/flanger`, but the chain goes into the chorus/flanger
 * at full level, the compressor looks 50 samples ahead instead of 32, the
 * chorus/flanger takes nothing below 200 Hz, and the amp type spans 0-2.
 * Parameters: 1-4 compressor sustain, attack (the manuals swap these two
 * names), level and switch, 5 drive type (OD, DS), 6 drive, 7 amp type,
 * 8 amp switch, 9 drive switch, 10 low gain, 11-13 mid frequency, Q and
 * gain, 14 high gain, 15 chorus or flanger, 16 rate (Rate2 column),
 * 17 depth, 18 flanger feedback, 19 chorus level, 20 level. EFX control
 * source 1 moves the drive, source 2 the chorus level.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../blocks/drive.h"
#include "multi_effect.h"

/* The hardware's rate, for the compressor's 50-sample lookahead. */
#define HARDWARE_RATE 32000.0

typedef struct {
	SS_GSMultiFX base;
	SS_EFXMultiCompressor compressor;
	SS_EFXMultiDrive drive;
	SS_EFXMultiEQ eq;
	SS_EFXMultiModulation modulation;
} SS_BassMultiFX;

static const uint8_t BASS_MULTI_DEFAULTS[20] = {
	0x48, 0x64, 0x4b, 0x01, 0x00, 0x30, 0x00, 0x00, 0x01, 0x42,
	0x48, 0x01, 0x44, 0x40, 0x00, 0x05, 0x14, 0x66, 0x40, 0x4c
};

/* The switches, the amp type 0-2 and the mid Q 0-4 are limited. */
static const uint8_t BASS_MULTI_LIMITS[20] = {
	127, 127, 127, 1, 1, 127, 2, 1, 1, 127,
	127, 4, 127, 127, 1, 127, 127, 127, 127, 127
};

static void bm_clear(SS_BassMultiFX *e) {
	ss_efx_mono_mix_clear(&e->base.mix);
	ss_efx_lag_clear(&e->base.lag);
	ss_efx_multi_compressor_clear(&e->compressor);
	ss_efx_multi_drive_clear(&e->drive);
	ss_efx_multi_eq_clear(&e->eq);
	ss_efx_multi_modulation_clear(&e->modulation);
}

static void bm_update(SS_BassMultiFX *e) {
	const uint8_t *p = e->base.parameters;
	ss_efx_multi_compressor_update(&e->compressor, p);
	/* The drive switch bypasses the amp too. */
	ss_efx_multi_drive_update(&e->drive, p[4] == 1,
		ss_efx_multi_controlled(&e->base, 0, 5), p[6], p[7] == 1, p[8] == 1);
	ss_efx_multi_eq_set_shelves(&e->eq, p[9], p[13]);
	ss_efx_multi_eq_set_mid(&e->eq, p[10], p[11], p[12]);
	ss_efx_multi_modulation_update(&e->modulation, p[14] == 1, p[15], p[16], p[17],
		ss_efx_multi_controlled(&e->base, 1, 18));
	e->base.gain = ss_efx_level_gain(p[19]) * SS_EFX_STAGE_OUTPUT;
}

static void bm_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_BassMultiFX *e = (SS_BassMultiFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		const double x = ss_efx_multi_compressor_process(&e->compressor,
			ss_efx_mono_mix_process(&e->base.mix, iL[i], iR[i]) * SS_EFX_MONO_INPUT);
		/* The chain goes into the chorus/flanger at full level. */
		ss_efx_multi_modulation_process(&e->modulation,
			ss_efx_multi_eq_process(&e->eq,
				ss_efx_multi_drive_process(&e->drive, x)));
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

static void bm_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_BassMultiFX *e = (SS_BassMultiFX *)self;
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	/* Like the hardware, a value outside the type's range is ignored. */
	if(v < 0 || v > BASS_MULTI_LIMITS[idx]) return;
	e->base.parameters[idx] = (uint8_t)v;
	bm_update(e);
}

static void bm_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_BassMultiFX *e = (SS_BassMultiFX *)self;
	ss_efx_multi_set_control(&e->base, offset1, offset2);
	bm_update(e);
}

static void bm_reset(SS_InsertionProcessor *self) {
	SS_BassMultiFX *e = (SS_BassMultiFX *)self;
	memcpy(e->base.parameters, BASS_MULTI_DEFAULTS, 20);
	bm_clear(e);
	bm_update(e);
}

static void bm_free(SS_InsertionProcessor *self) {
	SS_BassMultiFX *e = (SS_BassMultiFX *)self;
	ss_efx_multi_drive_free(&e->drive);
	ss_efx_multi_modulation_free(&e->modulation);
	ss_efx_multi_free(&e->base);
	free(e);
}

SS_InsertionProcessor *ss_insertion_bass_multi_create(uint32_t type,
	uint32_t sample_rate, uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_BassMultiFX *e = (SS_BassMultiFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	const double sr = (double)sample_rate;
	ss_efx_multi_init(&e->base, type, sr, BASS_MULTI_DEFAULTS);
	e->base.base.process = bm_process;
	e->base.base.set_parameter = bm_set_param;
	e->base.base.set_control = bm_set_control;
	e->base.base.reset = bm_reset;
	e->base.base.free = bm_free;
	/* The compressor looks 50 samples ahead, not its usual 32. */
	ss_efx_multi_compressor_init(&e->compressor, sr, 50.0 / HARDWARE_RATE);
	ss_efx_multi_drive_init(&e->drive, sr,
		&SS_EFX_DRIVE_BASS_OVERDRIVE, &SS_EFX_DRIVE_BASS_DISTORTION,
		1.0, false, true);
	ss_efx_multi_eq_init(&e->eq, sr);
	ss_efx_multi_modulation_init(&e->modulation, sr);
	/* The chorus/flanger takes nothing below 200 Hz (the hardware's
	 * one-pole, pole 123/128). */
	ss_efx_multi_modulation_set_high_pass(&e->modulation, 202.88, 252.0 / 251.0);
	e->base.base.reset(&e->base.base);
	return &e->base.base;
}
