/**
 * tap_delay.c
 * Triple Tap (0x0152) and Quad Tap (0x0153) — the Sound Canvas VA models.
 * Port of upstream
 * effects/gs/implementation/dsp/effects/tap_delay.ts: the mono input (the
 * left side one 32 kHz sample late) into one line with several taps, tap 1
 * feeding back through the HF damp, the outputs taking the raw taps each with
 * its own gain per side.  The left output reads every tap one 32 kHz sample
 * before the right one, which is why each tap is there twice.
 *
 * Triple Tap: parameters 1-3 delay center, left, right (Dly1 column, up to
 * 115), 4 feedback, 5-7 level center, left, right, 8 HF damp, 16 balance,
 * 17 low gain, 18 high gain, 20 level.  The center tap goes to both sides and
 * feeds back.  EFX control source 1 modulates the feedback, source 2 the
 * balance.
 *
 * Quad Tap: parameters 1-4 delays, 5-8 levels, 9 feedback, 10 HF damp, then
 * the same output stage.  The pans are fixed, and the outer taps are inverted
 * on their main side -- on the hardware too.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "../blocks/delay.h"
#include "../blocks/mono_mix.h"
#include "../blocks/stereo_output.h"

/* The highest value a delay parameter takes; above it the Dly1 column is
 * 1000 ms anyway, but SC-VA stores the clamped byte too. */
#define MAX_DELAY_VALUE 115

/* Quad Tap's fixed pans per tap, the left side (the right is the mirror
 * image). */
static const double QUAD_PANS[4] = { -103.0 / 128.0, 77.0 / 128.0,
	                                     51.0 / 128.0, 25.0 / 128.0 };

typedef struct {
	SS_InsertionProcessor base;
	uint8_t parameters[20];
	/* A control offset is signed: a depth under 50 % subtracts from the
	 * parameter it drives. */
	int8_t control[2];
	/* The delay parameters, which take the 115 clamp. */
	const uint8_t *time_params;
	int time_count;
	/* Where this type keeps its feedback and HF damp words. */
	int feedback_param, hf_param;
	double *gains_l, *gains_r;
	int tap_count;
	SS_EFXMonoMix mix;
	SS_GSTapDelay delay;
	SS_GSStereoOutput output;
	double feedback;
} SS_TapDelayFX;

static const uint8_t TRIPLE_TIMES[3] = { 0, 1, 2 };
static const uint8_t QUAD_TIMES[4] = { 0, 1, 2, 3 };

static const uint8_t TRIPLE_DEFAULTS[20] = {
	0x14, 0x00, 0x07, 0x50, 0x7f, 0x7f, 0x7f, 0x7f, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x30, 0x40, 0x40, 0x00, 0x7f
};
static const uint8_t QUAD_DEFAULTS[20] = {
	0x3c, 0x14, 0x28, 0x00, 0x7f, 0x7f, 0x7f, 0x7f, 0x50, 0x7f,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x30, 0x40, 0x40, 0x00, 0x7f
};

static int td_controlled(const SS_TapDelayFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

/** The taps, the loop and the output stage. */
static void td_update_delay(SS_TapDelayFX *e, int feedback, int hf) {
	const uint8_t *p = e->parameters;
	for(int tap = 0; tap < e->tap_count; tap++) {
		const double ms = ss_efx_delay1(p[e->time_params[tap]]);
		/* The left output reads one 32 kHz sample before the right one. */
		ss_gs_tap_delay_set_tap(&e->delay, tap, ms - SS_EFX_STEP_MS);
		ss_gs_tap_delay_set_tap(&e->delay, tap + e->tap_count, ms);
	}
	e->feedback = ss_efx_feedback_gain(feedback);
	ss_gs_tap_delay_set_hf_damp(&e->delay, ss_efx_hf_damp(hf));
	ss_gs_stereo_output_set(&e->output, td_controlled(e, 1, 15), p[16], p[17],
		ss_efx_level_gain(p[19]) * SS_EFX_STAGE_GAIN);
}

static void td_update(SS_TapDelayFX *e) {
	const uint8_t *p = e->parameters;
	if(e->base.type == 0x0152) {
		/* The center tap goes to both sides; the other two go to one each. */
		e->gains_l[0] = e->gains_r[0] = ss_efx_level_gain(p[4]);
		e->gains_l[1] = ss_efx_level_gain(p[5]);
		e->gains_r[2] = ss_efx_level_gain(p[6]);
		td_update_delay(e, td_controlled(e, 0, 3), p[7]);
	} else {
		for(int tap = 0; tap < 4; tap++) {
			const double level = ss_efx_level_gain(p[4 + tap]);
			e->gains_l[tap] = level * QUAD_PANS[tap];
			e->gains_r[tap] = level * QUAD_PANS[3 - tap];
		}
		td_update_delay(e, td_controlled(e, 0, 8), p[9]);
	}
}

static void td_clear(SS_TapDelayFX *e) {
	ss_efx_mono_mix_clear(&e->mix);
	ss_gs_tap_delay_clear(&e->delay);
	ss_gs_stereo_output_clear(&e->output);
}

static void td_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_TapDelayFX *e = (SS_TapDelayFX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	for(int i = 0; i < n; i++) {
		const double l = iL[i];
		const double r = iR[i];
		ss_gs_tap_delay_process(&e->delay,
			ss_efx_mono_mix_process(&e->mix, l, r) * SS_EFX_LINE_INPUT +
			ss_gs_tap_delay_feedback(&e->delay, 1) * e->feedback);
		double left = 0, right = 0;
		for(int tap = 0; tap < e->tap_count; tap++) {
			left += e->gains_l[tap] * e->delay.output[tap];
			right += e->gains_r[tap] * e->delay.output[tap + e->tap_count];
		}
		ss_gs_stereo_output_process(&e->output, l, left, r, right);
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

static void td_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_TapDelayFX *e = (SS_TapDelayFX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v > 127) return;
	for(int i = 0; i < e->time_count; i++) {
		if(e->time_params[i] == idx) {
			if(v > MAX_DELAY_VALUE) v = MAX_DELAY_VALUE;
			break;
		}
	}
	e->parameters[idx] = (uint8_t)v;
	td_update(e);
}

static void td_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_TapDelayFX *e = (SS_TapDelayFX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	td_update(e);
}

static void td_reset(SS_InsertionProcessor *self) {
	SS_TapDelayFX *e = (SS_TapDelayFX *)self;
	memcpy(e->parameters, e->base.type == 0x0152 ? TRIPLE_DEFAULTS : QUAD_DEFAULTS,
		sizeof(TRIPLE_DEFAULTS));
	td_clear(e);
	td_update(e);
}

static void td_free(SS_InsertionProcessor *self) {
	SS_TapDelayFX *e = (SS_TapDelayFX *)self;
	ss_efx_mono_mix_free(&e->mix);
	ss_gs_tap_delay_free(&e->delay);
	free(e);
}

static SS_InsertionProcessor *td_create(uint32_t type, uint32_t sample_rate,
	int taps, const uint8_t *times) {
	SS_TapDelayFX *e = (SS_TapDelayFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = td_process;
	e->base.set_parameter = td_set_param;
	e->base.set_control = td_set_control;
	e->base.reset = td_reset;
	e->base.free = td_free;
	e->tap_count = taps;
	e->time_params = times;
	e->time_count = taps;
	double *const gains = (double *)calloc((size_t)taps * 2, sizeof(double));
	if(!gains) {
		free(e);
		return NULL;
	}
	e->gains_l = gains;
	e->gains_r = gains + taps;
	const double sr = (double)sample_rate;
	ss_efx_mono_mix_init(&e->mix, sr);
	/* Every tap is read twice, once per side; the right side's tap 1 is the
	 * line's own timing and feeds back. */
	if(!ss_gs_tap_delay_init(&e->delay, sr, 2 * taps, 1000.0)) {
		free(gains);
		ss_efx_mono_mix_free(&e->mix);
		free(e);
		return NULL;
	}
	ss_gs_tap_delay_set_feedback_tap(&e->delay, taps);
	ss_gs_stereo_output_init(&e->output, sr);
	td_reset(&e->base);
	return &e->base;
}

SS_InsertionProcessor *ss_insertion_triple_tap_delay_create(uint32_t type,
	uint32_t sample_rate, uint32_t max_buf_size) {
	(void)max_buf_size;
	return td_create(type, sample_rate, 3, TRIPLE_TIMES);
}

SS_InsertionProcessor *ss_insertion_quad_tap_delay_create(uint32_t type,
	uint32_t sample_rate, uint32_t max_buf_size) {
	(void)max_buf_size;
	return td_create(type, sample_rate, 4, QUAD_TIMES);
}
