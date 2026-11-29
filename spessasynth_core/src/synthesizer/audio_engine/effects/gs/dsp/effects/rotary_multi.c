/**
 * rotary_multi.c
 * Rotary Multi (0x0300): the Sound Canvas VA model. Port of upstream
 * effects/gs/implementation/dsp/effects/rotary_multi.ts: L+R summed mono, an
 * optionally driven path (the Humanizer's drive at half the level), a 3-band
 * EQ, then the rotary speaker at full level (the Rotary block halves its
 * input).  Parameters: 1 drive, 2 drive switch, 3 low gain, 4 mid frequency
 * (EQ column), 5 mid Q, 6 mid gain, 7 high gain, 8 low slow, 9 low fast,
 * 10 low accel, 11 low level, 12 high slow, 13 high fast, 14 high accel,
 * 15 high level (rates on the Rate1 column), 16 separation, 17 speed (slow,
 * fast from 64), 20 level.  EFX control source 1 moves the drive, source 2
 * the speed.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "../blocks/mono_mix.h"
#include "../blocks/drive.h"
#include "../blocks/rotary.h"
#include "multi_effect.h"

/* The gain into the rotary: the EQ's output byte (127/128), and twice the
 * level the Rotary block expects (it halves its input, Rotary Multi's program
 * does not). */
#define ROTARY_GAIN ((2 * 127.0) / 128.0)

typedef struct {
	SS_InsertionProcessor base;
	uint8_t parameters[20];
	/* A control offset is signed: an offset under half subtracts from the
	 * parameter it drives. */
	int8_t control[2];
	SS_EFXMonoMix mix;
	SS_EFXDrive drive;
	SS_EFXMultiEQ eq;
	SS_GSRotary rotary;
	bool driveOn;
	double gain;
} SS_RotaryMultiFX;

static const uint8_t ROTARY_MULTI_DEFAULTS[20] = {
	0x0d, 0x01, 0x40, 0x48, 0x00, 0x40, 0x40, 0x06, 0x71, 0x18,
	0x7f, 0x11, 0x78, 0x58, 0x40, 0x60, 0x00, 0x00, 0x00, 0x60
};

/* The drive switch is 0-1 and the mid Q 0-4; every other column is 0-127. */
static const uint8_t ROTARY_MULTI_LIMITS[20] = {
	127, 1, 127, 127, 4, 127, 127, 127, 127, 127,
	127, 127, 127, 127, 127, 127, 127, 127, 127, 127
};

static int rm_controlled(const SS_RotaryMultiFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void rm_update(SS_RotaryMultiFX *e) {
	const uint8_t *p = e->parameters;
	ss_efx_drive_set_drive(&e->drive, rm_controlled(e, 0, 0));
	e->driveOn = p[1] == 1;
	ss_efx_multi_eq_set_shelves(&e->eq, p[2], p[6]);
	ss_efx_multi_eq_set_mid(&e->eq, p[3], p[4], p[5]);
	const bool fast = rm_controlled(e, 1, 16) >= 64;
	/* The fast switch (parameter 17, with its control offset) swaps which
	 * slow and fast rate each rotor ramps to. */
	ss_gs_rotary_set_rates(&e->rotary,
		ss_efx_rate1(p[fast ? 12 : 11]), ss_efx_rate1(p[fast ? 8 : 7]));
	ss_gs_rotary_set_acceleration(&e->rotary,
		ss_efx_slew_time(p[13]), ss_efx_slew_time(p[9]));
	ss_gs_rotary_set_levels(&e->rotary,
		ss_efx_level_gain(p[14]), ss_efx_level_gain(p[10]));
	ss_gs_rotary_set_separation(&e->rotary, ss_efx_level_gain(p[15]));
	e->gain = ss_efx_level_gain(p[19]) * SS_EFX_STAGE_OUTPUT;
}

static void rm_clear(SS_RotaryMultiFX *e) {
	ss_efx_mono_mix_clear(&e->mix);
	ss_efx_drive_clear(&e->drive);
	ss_efx_multi_eq_clear(&e->eq);
	ss_gs_rotary_clear(&e->rotary);
}

static void rm_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_RotaryMultiFX *e = (SS_RotaryMultiFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		const double x = ss_efx_mono_mix_process(&e->mix, iL[i], iR[i]) * SS_EFX_MONO_INPUT;
		/* Both paths run, so the switch does not click. */
		const double driven = ss_efx_drive_process(&e->drive, x);
		ss_gs_rotary_process(&e->rotary, ROTARY_GAIN *
			ss_efx_multi_eq_process(&e->eq, e->driveOn ? driven : e->drive.input));
		const double ol = e->rotary.left * e->gain;
		const double or_ = e->rotary.right * e->gain;
		oL[start + i] = (float)ol;
		oR[start + i] = (float)or_;
		/* The sends take the processed output, mono. */
		const double mono = (ol + or_) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void rm_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_RotaryMultiFX *e = (SS_RotaryMultiFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	/* Like the hardware, a value outside the type's range is ignored. */
	if(v < 0 || v > ROTARY_MULTI_LIMITS[idx]) return;
	e->parameters[idx] = (uint8_t)v;
	rm_update(e);
}

static void rm_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_RotaryMultiFX *e = (SS_RotaryMultiFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	rm_update(e);
}

static void rm_reset(SS_InsertionProcessor *self) {
	SS_RotaryMultiFX *e = (SS_RotaryMultiFX *)self;
	memcpy(e->parameters, ROTARY_MULTI_DEFAULTS, sizeof(ROTARY_MULTI_DEFAULTS));
	rm_clear(e);
	rm_update(e);
	/* A type select finds both rotors already at their target rate. */
	ss_gs_rotary_settle(&e->rotary);
}

static void rm_free(SS_InsertionProcessor *self) {
	SS_RotaryMultiFX *e = (SS_RotaryMultiFX *)self;
	ss_efx_mono_mix_free(&e->mix);
	ss_efx_drive_free(&e->drive);
	ss_gs_rotary_free(&e->rotary);
	free(e);
}

SS_InsertionProcessor *ss_insertion_rotary_multi_create(uint32_t type,
	uint32_t sample_rate, uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_RotaryMultiFX *e = (SS_RotaryMultiFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = rm_process;
	e->base.set_parameter = rm_set_param;
	e->base.set_control = rm_set_control;
	e->base.reset = rm_reset;
	e->base.free = rm_free;
	const double sr = (double)sample_rate;
	ss_efx_mono_mix_init(&e->mix, sr);
	ss_efx_drive_init(&e->drive, sr);
	ss_efx_drive_set_preset(&e->drive, &SS_EFX_DRIVE_ROTARY_MULTI);
	ss_efx_multi_eq_init(&e->eq, sr);
	ss_gs_rotary_init(&e->rotary, sr);
	e->base.reset(&e->base);
	return &e->base;
}
