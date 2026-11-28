/*
 * drive_combination.c
 * OD and DS -> Chorus, Flanger, Delay (0x0200-0x0205) — the Sound Canvas VA
 * model.  Port of upstream
 * effects/gs/implementation/dsp/effects/{drive_combination,
 * drive_combinations}.ts: L+R -> drive -> amp simulator -> pan, the panned
 * drive is the dry signal and its mono sum feeds the chorus, flanger or
 * delay, then the balance and the 2-band EQ per side.  Parameters: 1 drive,
 * 2 drive pan, 3 amp type (limit 3), 4 amp switch (limit 1), 6-9 the second
 * stage, 10 balance, 17 low gain, 18 high gain, 20 level.  EFX control source
 * 1 modulates the drive pan, source 2 the balance.
 *
 * Like the other mono input types the right output comes one 32 kHz sample
 * after the left one.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../blocks/amp_simulator.h"
#include "../blocks/drive.h"
#include "../blocks/mono_mix.h"
#include "../blocks/output_lag.h"
#include "../blocks/stereo_output.h"
#include "combination_stage.h"

typedef struct {
	SS_InsertionProcessor base;
	const uint8_t *defaults;
	const SS_EFXDrivePreset *preset;
	uint8_t parameters[20];
	uint8_t param_max[20];
	int8_t control[2];
	SS_EFXMonoMix mix;
	SS_EFXDrive drive;
	SS_EFXAmpSim amp;
	SS_CombStage *stage;
	SS_GSStereoOutput output;
	SS_EFXOutputLag lag;
	bool amp_on;
	double pan_l, pan_r, line_gain;
} SS_DriveCombFX;

static const uint8_t ODC_DEFAULTS[20] = {
	0x30, 0x40, 0x01, 0x00, 0x00, 0x0a, 0x08, 0x48, 0x00, 0x40,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x00, 0x50
};
static const uint8_t ODF_DEFAULTS[20] = {
	0x30, 0x40, 0x01, 0x00, 0x00, 0x10, 0x0b, 0x28, 0x68, 0x20,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x00, 0x50
};
static const uint8_t ODD_DEFAULTS[20] = {
	0x30, 0x40, 0x01, 0x00, 0x00, 0x6f, 0x50, 0x7f, 0x00, 0x30,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x00, 0x50
};
static const uint8_t DSC_DEFAULTS[20] = {
	0x30, 0x40, 0x01, 0x00, 0x00, 0x0a, 0x08, 0x48, 0x00, 0x40,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x00, 0x48
};
static const uint8_t DSF_DEFAULTS[20] = {
	0x30, 0x40, 0x01, 0x00, 0x00, 0x0b, 0x0b, 0x18, 0x68, 0x20,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x00, 0x48
};
static const uint8_t DSD_DEFAULTS[20] = {
	0x30, 0x40, 0x01, 0x00, 0x00, 0x6f, 0x50, 0x7f, 0x00, 0x30,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x00, 0x48
};

static int dc_controlled(const SS_DriveCombFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void dc_update(SS_DriveCombFX *e) {
	const uint8_t *p = e->parameters;
	ss_efx_drive_set_preset(&e->drive, e->preset);
	ss_efx_drive_set_drive(&e->drive, p[0]);
	ss_efx_amp_sim_set_type(&e->amp, p[2]);
	e->amp_on = p[3] == 1;
	const int pan = dc_controlled(e, 0, 1);
	e->pan_l = ss_efx_pan_left(pan);
	e->pan_r = ss_efx_pan_right(pan);
	/* The line takes the mono sum of the panned drive. */
	e->line_gain = ((e->pan_l + e->pan_r) / 2) * SS_EFX_LINE_INPUT;
	e->stage->update(e->stage, p, 5, p[8]);
	ss_gs_stereo_output_set(&e->output, dc_controlled(e, 1, 9), p[16], p[17],
		ss_efx_level_gain(p[19]) * SS_EFX_STAGE_OUTPUT);
}

static void dc_clear(SS_DriveCombFX *e) {
	ss_efx_mono_mix_clear(&e->mix);
	ss_efx_drive_clear(&e->drive);
	ss_efx_amp_sim_clear(&e->amp);
	e->stage->clear(e->stage);
	ss_gs_stereo_output_clear(&e->output);
	ss_efx_lag_clear(&e->lag);
}

static void dc_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_DriveCombFX *e = (SS_DriveCombFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		double y = ss_efx_drive_process(&e->drive,
			ss_efx_mono_mix_process(&e->mix, iL[i], iR[i]) * SS_EFX_MONO_INPUT);
		/* The amp runs when it is switched off too, so switching it on does
		 * not click. */
		const double amp = ss_efx_amp_sim_process(&e->amp, y);
		if(e->amp_on) y = amp;
		e->stage->process(e->stage, y * e->line_gain);
		ss_gs_stereo_output_process(&e->output, e->pan_l * y, e->stage->left,
			e->pan_r * y, e->stage->right);
		const double ol = e->output.left;
		const double or = ss_efx_lag_process(&e->lag, e->output.right);
		oL[start + i] = (float)((double)oL[start + i] + ol);
		oR[start + i] = (float)((double)oR[start + i] + or);
		const double mono = (ol + or) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void dc_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_DriveCombFX *e = (SS_DriveCombFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v > e->param_max[idx]) return;
	e->parameters[idx] = (uint8_t)v;
	dc_update(e);
}

static void dc_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_DriveCombFX *e = (SS_DriveCombFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	dc_update(e);
}

static void dc_reset(SS_InsertionProcessor *self) {
	SS_DriveCombFX *e = (SS_DriveCombFX *)self;
	memcpy(e->parameters, e->defaults, sizeof(e->parameters));
	dc_clear(e);
	dc_update(e);
}

static void dc_free(SS_InsertionProcessor *self) {
	SS_DriveCombFX *e = (SS_DriveCombFX *)self;
	ss_comb_stage_free(e->stage);
	ss_efx_lag_free(&e->lag);
	ss_efx_amp_sim_free(&e->amp);
	ss_efx_drive_free(&e->drive);
	ss_efx_mono_mix_free(&e->mix);
	free(e);
}

static SS_InsertionProcessor *drive_comb_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size, const SS_EFXDrivePreset *preset, const uint8_t *defaults,
	int stage_kind) {
	(void)max_buf_size;
	SS_DriveCombFX *e = (SS_DriveCombFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = dc_process;
	e->base.set_parameter = dc_set_param;
	e->base.set_control = dc_set_control;
	e->base.reset = dc_reset;
	e->base.free = dc_free;
	e->defaults = defaults;
	e->preset = preset;
	memset(e->param_max, 0x7f, sizeof(e->param_max));
	/* The amp type is one of four, the amp switch is two-way. */
	e->param_max[2] = 3;
	e->param_max[3] = 1;
	const double sr = (double)sample_rate;
	/* The dry signal is the drive's output, as late as the line's input, so
	 * the reads take nothing off. */
	e->stage = ss_comb_stage_create(stage_kind, sr, 0);
	if(!e->stage) {
		free(e);
		return NULL;
	}
	ss_efx_mono_mix_init(&e->mix, sr);
	ss_efx_drive_init(&e->drive, sr);
	ss_efx_amp_sim_init(&e->amp, sr);
	ss_gs_stereo_output_init(&e->output, sr);
	ss_efx_lag_init(&e->lag, sr, 1);
	dc_reset(&e->base);
	return &e->base;
}

SS_InsertionProcessor *ss_insertion_overdrive_chorus_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	return drive_comb_create(type, sample_rate, max_buf_size,
		&SS_EFX_DRIVE_GUITAR_OVERDRIVE, ODC_DEFAULTS, SS_COMB_STAGE_CHORUS);
}

SS_InsertionProcessor *ss_insertion_overdrive_flanger_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	return drive_comb_create(type, sample_rate, max_buf_size,
		&SS_EFX_DRIVE_GUITAR_OVERDRIVE, ODF_DEFAULTS, SS_COMB_STAGE_FLANGER);
}

SS_InsertionProcessor *ss_insertion_overdrive_delay_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	return drive_comb_create(type, sample_rate, max_buf_size,
		&SS_EFX_DRIVE_GUITAR_OVERDRIVE, ODD_DEFAULTS, SS_COMB_STAGE_DELAY);
}

SS_InsertionProcessor *ss_insertion_distortion_chorus_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	return drive_comb_create(type, sample_rate, max_buf_size,
		&SS_EFX_DRIVE_GUITAR_DISTORTION_HP, DSC_DEFAULTS, SS_COMB_STAGE_CHORUS);
}

SS_InsertionProcessor *ss_insertion_distortion_flanger_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	return drive_comb_create(type, sample_rate, max_buf_size,
		&SS_EFX_DRIVE_GUITAR_DISTORTION_HP, DSF_DEFAULTS, SS_COMB_STAGE_FLANGER);
}

SS_InsertionProcessor *ss_insertion_distortion_delay_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	return drive_comb_create(type, sample_rate, max_buf_size,
		&SS_EFX_DRIVE_GUITAR_DISTORTION_HP, DSD_DEFAULTS, SS_COMB_STAGE_DELAY);
}
