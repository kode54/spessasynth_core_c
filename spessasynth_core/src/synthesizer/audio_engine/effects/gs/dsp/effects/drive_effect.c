/**
 * drive_effect.c
 * Overdrive (0x0110) and Distortion (0x0111) — the Sound Canvas VA model.
 * Port of upstream effects/gs/implementation/dsp/effects/{drive_effect,
 * overdrive,distortion}.ts: L+R -> mono mix -> drive -> amp simulator ->
 * shelves -> pan. Parameters: 1 drive (limit 3), 2 amp type (limit 1),
 * 3 amp switch, 17 low gain, 18 high gain, 19 pan, 20 level. EFX control
 * source 1 modulates the drive, source 2 the pan.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../blocks/first_order_filter.h"
#include "../blocks/amp_simulator.h"
#include "../blocks/drive.h"
#include "../blocks/mono_mix.h"
#include "../blocks/mono_pan.h"

#define LOW_200 224.5
#define HIGH_4K 3969.0

typedef struct {
	SS_InsertionProcessor base;
	const uint8_t *defaults;
	uint8_t parameters[20];
	int8_t control[2];
	SS_EFXMonoMix mix;
	SS_EFXDrive drive;
	SS_EFXAmpSim amp;
	SS_GSFirstOrder lowShelf, highShelf;
	SS_EFXMonoPan pan;
	bool ampOn;
} SS_DriveFX;

static const uint8_t OD_DEFAULTS[20] = {
	0x30, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x40, 0x60
};
static const uint8_t DS_DEFAULTS[20] = {
	0x4c, 0x03, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x38, 0x40, 0x54
};

static int dr_controlled(const SS_DriveFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void dr_update(SS_DriveFX *e) {
	const uint8_t *p = e->parameters;
	ss_efx_drive_set_drive(&e->drive, dr_controlled(e, 0, 0));
	ss_efx_amp_sim_set_type(&e->amp, p[1]);
	/* The amp keeps running while switched off, like on the hardware, so
	 * switching it on does not click. */
	e->ampOn = p[2] == 1;
	const double lowGain = ss_efx_shelf_gain(p[16]);
	const double highGain = ss_efx_shelf_gain(p[17]);
	ss_gs_fo_low_shelf(&e->lowShelf, LOW_200, lowGain);
	ss_gs_fo_high_shelf(&e->highShelf, HIGH_4K, highGain);
	ss_efx_mono_pan_set(&e->pan, dr_controlled(e, 1, 18),
		ss_efx_level_gain(p[19]) * SS_EFX_STAGE_OUTPUT);
}

static void dr_clear(SS_DriveFX *e) {
	ss_efx_mono_mix_clear(&e->mix);
	ss_efx_drive_clear(&e->drive);
	ss_efx_amp_sim_clear(&e->amp);
	ss_gs_fo_clear(&e->lowShelf); ss_gs_fo_clear(&e->highShelf);
	ss_efx_mono_pan_clear(&e->pan);
}

static void dr_process(SS_InsertionProcessor *self,
                       const float *iL, const float *iR,
                       float *oL, float *oR,
                       float *oRev, float *oCho, float *oDel,
                       int start, int n) {
	SS_DriveFX *e = (SS_DriveFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		double y = ss_efx_drive_process(&e->drive,
			ss_efx_mono_mix_process(&e->mix, iL[i], iR[i]) * SS_EFX_MONO_INPUT);
		const double amp = ss_efx_amp_sim_process(&e->amp, y);
		if(e->ampOn) y = amp;
		y = (double)ss_gs_fo_process(&e->highShelf,
			(float)ss_gs_fo_process(&e->lowShelf, (float)y));
		ss_efx_mono_pan_process(&e->pan, y);
		const double ol = e->pan.left;
		const double or = e->pan.right;
		oL[start + i] = (float)((double)oL[start + i] + ol);
		oR[start + i] = (float)((double)oR[start + i] + or);
		const double mono = (ol + or) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void dr_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_DriveFX *e = (SS_DriveFX *)self;
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(idx == 1 && v > 3) return; /* amp type */
	if(idx == 2 && v > 1) return; /* amp switch */
	if(v < 0 || v > 127) return;
	e->parameters[idx] = (uint8_t)v;
	dr_update(e);
}

static void dr_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_DriveFX *e = (SS_DriveFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	dr_update(e);
}

static void dr_reset(SS_InsertionProcessor *self) {
	SS_DriveFX *e = (SS_DriveFX *)self;
	memcpy(e->parameters, e->defaults, sizeof(e->parameters));
	dr_clear(e);
	dr_update(e);
}

static void dr_free(SS_InsertionProcessor *self) {
	SS_DriveFX *e = (SS_DriveFX *)self;
	ss_efx_mono_mix_free(&e->mix);
	ss_efx_drive_free(&e->drive);
	ss_efx_amp_sim_free(&e->amp);
	ss_efx_mono_pan_free(&e->pan);
	free(e);
}

static SS_InsertionProcessor *drive_create(uint32_t type, uint32_t sample_rate,
                                           uint32_t max_buf_size,
                                           const SS_EFXDrivePreset *preset,
                                           const uint8_t *defaults) {
	(void)max_buf_size;
	SS_DriveFX *e = (SS_DriveFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = dr_process;
	e->base.set_parameter = dr_set_param;
	e->base.set_control = dr_set_control;
	e->base.reset = dr_reset;
	e->base.free = dr_free;
	e->defaults = defaults;
	const double sr = (double)sample_rate;
	ss_efx_mono_mix_init(&e->mix, sr);
	ss_efx_drive_init(&e->drive, sr);
	ss_efx_drive_set_preset(&e->drive, preset);
	ss_efx_amp_sim_init(&e->amp, sr);
	ss_gs_fo_init(&e->lowShelf, sr);
	ss_gs_fo_init(&e->highShelf, sr);
	ss_efx_mono_pan_init(&e->pan, sr);
	dr_reset(&e->base);
	return &e->base;
}

SS_InsertionProcessor *ss_insertion_overdrive_create(uint32_t type, uint32_t sample_rate,
                                                     uint32_t max_buf_size) {
	return drive_create(type, sample_rate, max_buf_size,
		&SS_EFX_DRIVE_GUITAR_OVERDRIVE, OD_DEFAULTS);
}

SS_InsertionProcessor *ss_insertion_distortion_create(uint32_t type, uint32_t sample_rate,
                                                      uint32_t max_buf_size) {
	return drive_create(type, sample_rate, max_buf_size,
		&SS_EFX_DRIVE_GUITAR_DISTORTION, DS_DEFAULTS);
}
