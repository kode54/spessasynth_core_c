/**
 * humanizer.c
 * Humanizer (0x0103) — the Sound Canvas VA model. Port of upstream
 * effects/gs/implementation/dsp/effects/humanizer.ts: L+R summed mono, an
 * optionally driven path, the vowel formant filter, a low and high shelf, and
 * a panned output.  Both the drive and its bypass run every sample, so
 * flipping the drive switch does not click.  Parameters: 1 drive, 2 drive
 * switch, 3 vowel (a, i, u, e, o), 4 accel, 17 low gain, 18 high gain,
 * 19 pan, 20 level.  EFX control source 1 moves the vowel (up to 4 vowels
 * either way), source 2 the level.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "../blocks/mono_mix.h"
#include "../blocks/drive.h"
#include "../blocks/first_order_filter.h"
#include "../blocks/formant_filter.h"
#include "../blocks/shelf_eq.h"
#include "../blocks/mono_pan.h"

typedef struct {
	SS_InsertionProcessor base;
	uint8_t parameters[20];
	/* A control offset is signed: a depth under 50 % subtracts from the
	 * parameter it drives. */
	int8_t control[2];
	SS_EFXMonoMix mix;
	SS_EFXDrive drive;
	/* The drive's own DC blocker, for the path around it when the drive is
	 * off. */
	SS_GSFirstOrder dcBlocker;
	SS_GSFormantFilter formants;
	SS_EFXShelfEQ shelves;
	SS_EFXMonoPan pan;
	bool driveOn;
} SS_HumanizerFX;

static const uint8_t HUMANIZER_DEFAULTS[20] = {
	0x30, 0x01, 0x00, 0x7f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x40, 0x7f
};

/* The drive switch is 0-1 and the vowel 0-4; every other column is 0-127. */
static const uint8_t HUMANIZER_MAX[20] = {
	127, 1, 4, 127, 127, 127, 127, 127, 127, 127,
	127, 127, 127, 127, 127, 127, 127, 127, 127, 127
};

static int hz_controlled(const SS_HumanizerFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void hz_update(SS_HumanizerFX *e) {
	const uint8_t *p = e->parameters;
	ss_efx_drive_set_drive(&e->drive, p[0]);
	e->driveOn = p[1] == 1;
	ss_gs_formant_filter_set_accel(&e->formants, ss_efx_slew_time(p[3]));
	/* Control source 1 slides the vowel, up to four places either way. */
	int vowel = (int)p[2] + ((int)e->control[0] * 5) / 128;
	if(vowel < 0) vowel = 0;
	if(vowel > 4) vowel = 4;
	ss_gs_formant_filter_set_vowel(&e->formants, vowel);
	ss_efx_shelf_eq_set_low(&e->shelves, SS_EFX_SHELF_LOW_200, ss_efx_shelf_gain(p[16]));
	ss_efx_shelf_eq_set_high(&e->shelves, SS_EFX_SHELF_HIGH_4K, ss_efx_shelf_gain(p[17]));
	/* The pan level carries one more 127/128 than the other effects'. */
	ss_efx_mono_pan_set(&e->pan, p[18],
		(ss_efx_level_gain(hz_controlled(e, 1, 19)) * SS_EFX_STAGE_OUTPUT * 127) / 128);
}

static void hz_clear(SS_HumanizerFX *e) {
	ss_efx_mono_mix_clear(&e->mix);
	ss_efx_drive_clear(&e->drive);
	ss_gs_fo_clear(&e->dcBlocker);
	ss_gs_formant_filter_clear(&e->formants);
	ss_efx_shelf_eq_clear(&e->shelves);
	ss_efx_mono_pan_clear(&e->pan);
}

static void hz_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_HumanizerFX *e = (SS_HumanizerFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		const double x = ss_efx_mono_mix_process(&e->mix, iL[i], iR[i]) * SS_EFX_MONO_INPUT;
		/* Both paths run, so the switch does not click. */
		const double driven = ss_efx_drive_process(&e->drive, x);
		const double dry = ss_gs_fo_process(&e->dcBlocker, x);
		ss_efx_mono_pan_process(&e->pan,
			ss_efx_shelf_eq_process(&e->shelves,
				ss_gs_formant_filter_process(&e->formants, e->driveOn ? driven : dry)));
		const double ol = e->pan.left;
		const double or_ = e->pan.right;
		oL[start + i] = (float)ol;
		oR[start + i] = (float)or_;
		/* The sends take the processed output, mono. */
		const double mono = (ol + or_) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void hz_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_HumanizerFX *e = (SS_HumanizerFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	/* Like the hardware, a value outside the type's range is ignored. */
	if(v < 0 || v > HUMANIZER_MAX[idx]) return;
	e->parameters[idx] = (uint8_t)v;
	hz_update(e);
}

static void hz_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_HumanizerFX *e = (SS_HumanizerFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	hz_update(e);
}

static void hz_reset(SS_InsertionProcessor *self) {
	SS_HumanizerFX *e = (SS_HumanizerFX *)self;
	memcpy(e->parameters, HUMANIZER_DEFAULTS, sizeof(HUMANIZER_DEFAULTS));
	hz_clear(e);
	hz_update(e);
}

static void hz_free(SS_InsertionProcessor *self) {
	SS_HumanizerFX *e = (SS_HumanizerFX *)self;
	ss_efx_mono_mix_free(&e->mix);
	ss_efx_drive_free(&e->drive);
	ss_efx_mono_pan_free(&e->pan);
	free(e);
}

SS_InsertionProcessor *ss_insertion_humanizer_create(uint32_t type,
	uint32_t sample_rate, uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_HumanizerFX *e = (SS_HumanizerFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = hz_process;
	e->base.set_parameter = hz_set_param;
	e->base.set_control = hz_set_control;
	e->base.reset = hz_reset;
	e->base.free = hz_free;
	const double sr = (double)sample_rate;
	ss_efx_mono_mix_init(&e->mix, sr);
	ss_efx_drive_init(&e->drive, sr);
	ss_efx_drive_set_preset(&e->drive, &SS_EFX_DRIVE_HUMANIZER);
	ss_gs_fo_init(&e->dcBlocker, sr);
	ss_gs_fo_highpass(&e->dcBlocker, SS_GS_DC_BLOCKER_HZ);
	ss_gs_formant_filter_init(&e->formants, sr);
	ss_efx_shelf_eq_init(&e->shelves, sr);
	ss_efx_mono_pan_init(&e->pan, sr);
	e->base.reset(&e->base);
	return &e->base;
}
