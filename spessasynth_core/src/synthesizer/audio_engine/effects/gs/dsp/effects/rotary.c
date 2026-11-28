/*
 * rotary.c
 * Rotary (0x0122) — the Sound Canvas VA model.  Port of upstream
 * effects/gs/implementation/dsp/effects/rotary.ts: L+R -> rotary -> the 2-band
 * EQ per side.  Parameters 1 low slow, 2 low fast, 3 low accel, 4 low level, 5
 * high slow, 6 high fast, 7 high accel, 8 high level (rates on the Rate1
 * column), 9 separation, 17 low gain, 18 high gain, 20 level.  EFX control
 * source 1 moves the speed (slow under 64, fast from 64), source 2 the level.
 *
 * The output is the shelf pair only: unlike most types there is no balance and
 * no stereo output stage here, so the level multiplies each side directly.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "../blocks/mono_mix.h"
#include "../blocks/rotary.h"
#include "../blocks/shelf_eq.h"

typedef struct {
	SS_InsertionProcessor base;
	uint8_t parameters[20];
	uint8_t param_max[20];
	int8_t control[2];
	SS_EFXMonoMix mix;
	SS_GSRotary rotary;
	SS_EFXShelfEQ shelves_l, shelves_r;
	double gain;
} SS_RotaryFX;

static const uint8_t ROTARY_DEFAULTS[20] = {
	0x06, 0x71, 0x18, 0x7f, 0x11, 0x78, 0x58, 0x40, 0x60, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x00, 0x7f
};

static int rotary_controlled(const SS_RotaryFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void rotary_update(SS_RotaryFX *e) {
	const uint8_t *p = e->parameters;
	const bool fast = rotary_controlled(e, 0, 10) >= 64;
	ss_gs_rotary_set_rates(&e->rotary,
		ss_efx_rate1(p[fast ? 5 : 4]), ss_efx_rate1(p[fast ? 1 : 0]));
	ss_gs_rotary_set_acceleration(&e->rotary, ss_efx_slew_time(p[6]),
		ss_efx_slew_time(p[2]));
	ss_gs_rotary_set_levels(&e->rotary, ss_efx_level_gain(p[7]),
		ss_efx_level_gain(p[3]));
	ss_gs_rotary_set_separation(&e->rotary, ss_efx_level_gain(p[8]));
	const double low_db = ss_efx_shelf_gain(p[16]);
	const double high_db = ss_efx_shelf_gain(p[17]);
	ss_efx_shelf_eq_set_low(&e->shelves_l, SS_EFX_SHELF_LOW_200, low_db);
	ss_efx_shelf_eq_set_high(&e->shelves_l, SS_EFX_SHELF_HIGH_4K, high_db);
	ss_efx_shelf_eq_set_low(&e->shelves_r, SS_EFX_SHELF_LOW_200, low_db);
	ss_efx_shelf_eq_set_high(&e->shelves_r, SS_EFX_SHELF_HIGH_4K, high_db);
	e->gain = ss_efx_level_gain(rotary_controlled(e, 1, 19)) * SS_EFX_STAGE_OUTPUT;
}

static void rotary_clear(SS_RotaryFX *e) {
	ss_efx_mono_mix_clear(&e->mix);
	ss_gs_rotary_clear(&e->rotary);
	ss_efx_shelf_eq_clear(&e->shelves_l);
	ss_efx_shelf_eq_clear(&e->shelves_r);
}

static void rotary_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_RotaryFX *e = (SS_RotaryFX *)self;
	const double gain = e->gain;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		ss_gs_rotary_process(&e->rotary,
			ss_efx_mono_mix_process(&e->mix, iL[i], iR[i]) * SS_EFX_MONO_INPUT);
		const double ol = ss_efx_shelf_eq_process(&e->shelves_l, e->rotary.left) * gain;
		const double or = ss_efx_shelf_eq_process(&e->shelves_r, e->rotary.right) * gain;
		oL[start + i] = (float)((double)oL[start + i] + ol);
		oR[start + i] = (float)((double)oR[start + i] + or);
		const double mono = (ol + or) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void rotary_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_RotaryFX *e = (SS_RotaryFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v > e->param_max[idx]) return;
	e->parameters[idx] = (uint8_t)v;
	rotary_update(e);
}

static void rotary_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_RotaryFX *e = (SS_RotaryFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	rotary_update(e);
}

static void rotary_reset(SS_InsertionProcessor *self) {
	SS_RotaryFX *e = (SS_RotaryFX *)self;
	memcpy(e->parameters, ROTARY_DEFAULTS, sizeof(e->parameters));
	rotary_clear(e);
	rotary_update(e);
	/* Both rotors start at their target rate, as after a type select. */
	ss_gs_rotary_settle(&e->rotary);
}

static void rotary_free(SS_InsertionProcessor *self) {
	SS_RotaryFX *e = (SS_RotaryFX *)self;
	ss_gs_rotary_free(&e->rotary);
	ss_efx_mono_mix_free(&e->mix);
	free(e);
}

SS_InsertionProcessor *ss_insertion_rotary_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_RotaryFX *e = (SS_RotaryFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = rotary_process;
	e->base.set_parameter = rotary_set_param;
	e->base.set_control = rotary_set_control;
	e->base.reset = rotary_reset;
	e->base.free = rotary_free;
	memset(e->param_max, 0x7f, sizeof(e->param_max));
	const double sr = (double)sample_rate;
	ss_efx_mono_mix_init(&e->mix, sr);
	ss_gs_rotary_init(&e->rotary, sr);
	ss_efx_shelf_eq_init(&e->shelves_l, sr);
	ss_efx_shelf_eq_init(&e->shelves_r, sr);
	rotary_reset(&e->base);
	return &e->base;
}
