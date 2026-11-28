/**
 * time_control_delay.c
 * Time Ctrl Delay (0x0154) — the Sound Canvas VA model. Port of upstream
 * effects/gs/implementation/dsp/effects/time_control_delay.ts: a mono delay
 * whose time slews toward its target, so changing it bends the pitch.  The HF
 * damp is in the loop and damps the reads, the output is panned.  The time is
 * the Dly2 column scaled by 127/128 -- 200 to 1000 ms, with no 115 clamp (SC-VA
 * wraps above 256 ms).  The left output reads one 32 kHz sample before the
 * right one, which is tap 0 and tap 1; tap 1 feeds back.
 *
 * Parameters: 1 delay (Dly2 column), 2 acceleration (the slew's time constant),
 * 3 feedback, 4 HF damp, 5 pan, 16 balance, 17 low gain, 18 high gain,
 * 20 level.  EFX control source 1 modulates the delay, source 2 the feedback --
 * unlike the other delays, the balance takes no control here.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "../hardware.h"
#include "../blocks/delay.h"
#include "../blocks/mono_mix.h"
#include "../blocks/stereo_output.h"

typedef struct {
	SS_InsertionProcessor base;
	uint8_t parameters[20];
	/* A control offset is signed: a depth under 50 % subtracts from the
	 * parameter it drives. */
	int8_t control[2];
	SS_EFXMonoMix mix;
	/* Tap 0 is the left output's read, tap 1 the right one's (and the
	 * feedback's). */
	SS_GSTapDelay delay;
	SS_GSStereoOutput output;
	/* The delay and its target in 32 kHz samples. */
	double position, target, slew, feedback, pan_l, pan_r;
	double sample_rate;
} SS_TimeCtrlDelayFX;

static const uint8_t TCD_DEFAULTS[20] = {
	0x3c, 0x50, 0x50, 0x7f, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x30, 0x40, 0x40, 0x00, 0x7f
};

static int tcd_controlled(const SS_TimeCtrlDelayFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void tcd_update(SS_TimeCtrlDelayFX *e) {
	const uint8_t *p = e->parameters;
	e->target = (ss_efx_delay2(tcd_controlled(e, 0, 0)) * 127.0 / 128.0) * 32.0;
	/* The slew per 32 kHz sample is 1 / (32000 x the time constant); the host
	 * gets the equivalent of that many steps. */
	const double step = 1.0 / (SS_GS_HARDWARE_RATE * ss_efx_slew_time(p[1]));
	e->slew = 1 - pow(1 - step, SS_GS_HARDWARE_RATE / e->sample_rate);
	e->feedback = ss_efx_feedback_gain(tcd_controlled(e, 1, 2));
	ss_gs_tap_delay_set_hf_damp(&e->delay, ss_efx_hf_damp(p[3]));
	e->pan_l = ss_efx_pan_left(p[4]);
	e->pan_r = ss_efx_pan_right(p[4]);
	ss_gs_stereo_output_set(&e->output, p[15], p[16], p[17],
		ss_efx_level_gain(p[19]) * SS_EFX_STAGE_GAIN);
}

static void tcd_clear(SS_TimeCtrlDelayFX *e) {
	ss_efx_mono_mix_clear(&e->mix);
	ss_gs_tap_delay_clear(&e->delay);
	ss_gs_stereo_output_clear(&e->output);
	/* The time slews up from zero after a type select. */
	e->position = 0;
}

static void tcd_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_TimeCtrlDelayFX *e = (SS_TimeCtrlDelayFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		const double l = iL[i];
		const double r = iR[i];
		e->position += e->slew * (e->target - e->position);
		/* The taps in ms; the left read is one 32 kHz sample early. */
		ss_gs_tap_delay_set_tap(&e->delay, 0, (e->position - 1.0) / 32.0);
		ss_gs_tap_delay_set_tap(&e->delay, 1, e->position / 32.0);
		ss_gs_tap_delay_process(&e->delay,
			ss_efx_mono_mix_process(&e->mix, l, r) * SS_EFX_LINE_INPUT +
			ss_gs_tap_delay_feedback(&e->delay, 1) * e->feedback);
		ss_gs_stereo_output_process(&e->output, l,
			e->pan_l * e->delay.output[0], r, e->pan_r * e->delay.output[1]);
		const double ol = e->output.left;
		const double or = e->output.right;
		oL[start + i] = (float)((double)oL[start + i] + ol);
		oR[start + i] = (float)((double)oR[start + i] + or);
		const double send = (ol + or) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + send * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + send * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + send * del);
	}
}

static void tcd_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_TimeCtrlDelayFX *e = (SS_TimeCtrlDelayFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v > 127) return;
	e->parameters[idx] = (uint8_t)v;
	tcd_update(e);
}

static void tcd_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_TimeCtrlDelayFX *e = (SS_TimeCtrlDelayFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	tcd_update(e);
}

static void tcd_reset(SS_InsertionProcessor *self) {
	SS_TimeCtrlDelayFX *e = (SS_TimeCtrlDelayFX *)self;
	memcpy(e->parameters, TCD_DEFAULTS, sizeof(TCD_DEFAULTS));
	tcd_clear(e);
	tcd_update(e);
}

static void tcd_free(SS_InsertionProcessor *self) {
	SS_TimeCtrlDelayFX *e = (SS_TimeCtrlDelayFX *)self;
	ss_efx_mono_mix_free(&e->mix);
	ss_gs_tap_delay_free(&e->delay);
	free(e);
}

SS_InsertionProcessor *ss_insertion_time_control_delay_create(uint32_t type,
	uint32_t sample_rate, uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_TimeCtrlDelayFX *e = (SS_TimeCtrlDelayFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = tcd_process;
	e->base.set_parameter = tcd_set_param;
	e->base.set_control = tcd_set_control;
	e->base.reset = tcd_reset;
	e->base.free = tcd_free;
	const double sr = (double)sample_rate;
	e->sample_rate = sr;
	ss_efx_mono_mix_init(&e->mix, sr);
	if(!ss_gs_tap_delay_init(&e->delay, sr, 2, 1000.0)) {
		ss_efx_mono_mix_free(&e->mix);
		free(e);
		return NULL;
	}
	ss_gs_tap_delay_set_feedback_tap(&e->delay, 1);
	/* A single-tap echo: the damp is in the loop and in the reads. */
	ss_gs_tap_delay_set_damp_taps(&e->delay, true);
	/* The time slews by itself. */
	ss_gs_tap_delay_set_crossfade(&e->delay, false);
	ss_gs_stereo_output_init(&e->output, sr);
	tcd_reset(&e->base);
	return &e->base;
}
