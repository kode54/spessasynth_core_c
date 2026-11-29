/*
 * lo_fi_1.c
 * Lo-Fi 1 (0x0172) — the Sound Canvas VA model.  Port of upstream
 * effects/gs/implementation/dsp/effects/lo_fi_1.ts: L+R through a compressor
 * (with a pre-filter), a low pass, the quantizer and a post filter (a high pass
 * and a dip at 1 kHz), mixed with the mono input by the balance, then the EQ
 * and the pan.  Parameters: 1 pre-filter (1 dry, 2-6 the compressor with a
 * gain of 2 to 7.94, 3 and 5 with a 4 kHz low pass), 2 lo-fi type (15 or 11
 * bits at 16000, 10667 or 8000 Hz), 3 post filter (high pass at 633 or 1595 Hz
 * and a dip at 1 kHz of Q 2, 1 or 0.5), 16 balance (the pan law), 17 low gain,
 * 18 high gain, 19 pan, 20 level.  EFX control source 1 modulates the balance,
 * source 2 the pan.
 *
 * The compressor's sustain and makeup are fixed (its own defaults, 72 and 100)
 * and both paths run every sample, so a pre-filter change does not click.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../hardware.h"
#include "../blocks/biquad.h"
#include "../blocks/delay_line.h"
#include "../blocks/dynamics.h"
#include "../blocks/first_order_filter.h"
#include "../blocks/lofi_quantizer.h"
#include "../blocks/mono_mix.h"
#include "../blocks/mono_pan.h"
#include "../blocks/shelf_eq.h"

typedef struct {
	SS_InsertionProcessor base;
	uint8_t parameters[20];
	uint8_t param_max[20];
	int8_t control[2];
	SS_EFXMonoMix mix;
	SS_EFXCompressor comp;
	/* The compressor's own DC blocker, for the dry path and the pre-filter
	 * that bypasses it. */
	SS_GSFirstOrder dcBlocker, lowPass;
	SS_LoFiQuantizer quantizer;
	SS_GSFirstOrder highPass;
	SS_EFXBiquad dip;
	SS_EFXShelfEQ shelves;
	SS_EFXMonoPan pan;
	/* The dry path, held back for the quantizer's latency. */
	SS_GSDelay dryLine;
	bool compressed, postOn;
	double dry, wet;
} SS_LoFi1FX;

static const uint8_t LF1_DEFAULTS[20] = {
	0x01, 0x05, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x7f, 0x40, 0x40, 0x40, 0x7f
};

/* The gain after the compressor per pre-filter (1 bypasses the compressor). */
static const double PRE_GAINS[6] = { 1, 2, 2, 4, 4, (2 * 127.0) / 32.0 };

/* The pre-filters' low pass: the hardware's bytes (b = 37/128, pole 53/128),
 * 4.0 kHz with -0.11 dB at DC. */
#define PRE_POLE (53.0 / 128.0)
#define PRE_HZ ((SS_GS_HARDWARE_RATE / M_PI) * atan((1 - PRE_POLE) / (1 + PRE_POLE)))
#define PRE_GAIN ((2 * 37) / 128.0 / (1 - PRE_POLE))

/* The post filters (1-6): the high pass as its bytes (b0, pole) and the dip at
 * 1 kHz (-12 dB), its poles and zeros at one frequency with the Q of each.
 * The first entry (parameter 3 = 1) is no post filter at all. */
typedef struct { bool on; int b0, pole; double hz, poleQ, zeroQ; } LF1_Post;
static const LF1_Post LF1_POSTS[6] = {
	{ false, 0, 0, 0, 0, 0 },
	{ true, 121, 113, 978.065, 1.0018, 4.11552 },
	{ true, 110, 93, 978.065, 1.0018, 4.11552 },
	{ true, 121, 113, 997.345, 0.50422, 1.96136 },
	{ true, 110, 93, 997.345, 0.50422, 1.96136 },
	{ true, 121, 113, 992.619, 0.25573, 1.02292 }
};

static int lf1_controlled(const SS_LoFi1FX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void lf1_update(SS_LoFi1FX *e) {
	const uint8_t *p = e->parameters;
	e->compressed = p[0] > 0;
	ss_efx_dynamics_set_post_gain(&e->comp.base, PRE_GAINS[p[0]]);
	if(p[0] == 2 || p[0] == 4) ss_gs_fo_lowpass(&e->lowPass, PRE_HZ, PRE_GAIN);
	else ss_gs_fo_gain(&e->lowPass, 127.0 / 128.0);
	ss_lofi_quantizer_set_type(&e->quantizer, p[1]);
	const LF1_Post *post = &LF1_POSTS[p[2]];
	e->postOn = post->on;
	if(post->on) {
		const double pole = post->pole / 128.0;
		ss_gs_fo_highpass_gain(&e->highPass,
			(SS_GS_HARDWARE_RATE / M_PI) * atan((1 - pole) / (1 + pole)),
			(2 * post->b0) / 128.0 / (1 + pole));
		ss_efx_biquad_pole_zero(&e->dip, post->hz, post->poleQ, post->hz, post->zeroQ);
	}
	const int balance = lf1_controlled(e, 0, 15);
	e->dry = ss_efx_pan_left(balance);
	e->wet = ss_efx_pan_right(balance);
	const double lowGain = ss_efx_shelf_gain(p[16]);
	const double highGain = ss_efx_shelf_gain(p[17]);
	ss_efx_shelf_eq_set_low(&e->shelves, SS_EFX_SHELF_LOW_200, lowGain);
	ss_efx_shelf_eq_set_high(&e->shelves, SS_EFX_SHELF_HIGH_4K, highGain);
	ss_efx_mono_pan_set(&e->pan, lf1_controlled(e, 1, 18),
		ss_efx_level_gain(p[19]) * SS_EFX_STAGE_OUTPUT);
}

static void lf1_clear(SS_LoFi1FX *e) {
	ss_efx_mono_mix_clear(&e->mix);
	ss_efx_compressor_clear(&e->comp);
	ss_gs_fo_clear(&e->dcBlocker);
	ss_gs_delay_clear(&e->dryLine);
	ss_gs_fo_clear(&e->lowPass);
	ss_lofi_quantizer_clear(&e->quantizer);
	ss_gs_fo_clear(&e->highPass);
	ss_efx_biquad_clear(&e->dip);
	ss_efx_shelf_eq_clear(&e->shelves);
	ss_efx_mono_pan_clear(&e->pan);
}

static void lf1_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_LoFi1FX *e = (SS_LoFi1FX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	const double dry = e->dry, wet = e->wet;
	const unsigned latency = (unsigned)e->quantizer.latency;
	for(int i = 0; i < n; i++) {
		/* The program saturates its stage like the Compressor and the Limiter. */
		const double x = ss_efx_mono_mix_process(&e->mix,
			ss_efx_saturate_at(iL[i], SS_EFX_SATURATED_INPUT),
			ss_efx_saturate_at(iR[i], SS_EFX_SATURATED_INPUT)) * SS_EFX_MONO_INPUT;
		const double now = ss_gs_fo_process(&e->dcBlocker, (float)x);
		/* The dry path waits for the quantizer's latency. */
		ss_gs_delay_write(&e->dryLine, (float)now);
		const double h = ss_gs_delay_read(&e->dryLine, latency);
		/* Both paths run, so a pre-filter change does not click. */
		const double c = ss_efx_compressor_process(&e->comp, x);
		double y = ss_lofi_quantizer_process(&e->quantizer, (127.0 / 128.0)
			* ss_gs_fo_process(&e->lowPass, (float)(e->compressed ? c : now)));
		if(e->postOn) {
			/* Every operation saturates: after pre-filter 6 the dip clips. */
			y = ss_efx_saturate(ss_efx_biquad_process(&e->dip,
				ss_efx_saturate(ss_gs_fo_process(&e->highPass, (float)y))));
		}
		ss_efx_mono_pan_process(&e->pan, ss_efx_shelf_eq_process(&e->shelves,
			wet * y + dry * h));
		const double ol = ss_efx_saturate_at(e->pan.left, SS_EFX_SATURATED_OUTPUT);
		const double or = ss_efx_saturate_at(e->pan.right, SS_EFX_SATURATED_OUTPUT);
		oL[start + i] = (float)((double)oL[start + i] + ol);
		oR[start + i] = (float)((double)oR[start + i] + or);
		const double mono = (ol + or) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void lf1_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_LoFi1FX *e = (SS_LoFi1FX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v > e->param_max[idx]) return;
	e->parameters[idx] = (uint8_t)v;
	lf1_update(e);
}

static void lf1_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_LoFi1FX *e = (SS_LoFi1FX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	lf1_update(e);
}

static void lf1_reset(SS_InsertionProcessor *self) {
	SS_LoFi1FX *e = (SS_LoFi1FX *)self;
	memcpy(e->parameters, LF1_DEFAULTS, sizeof(LF1_DEFAULTS));
	lf1_clear(e);
	lf1_update(e);
}

static void lf1_free(SS_InsertionProcessor *self) {
	SS_LoFi1FX *e = (SS_LoFi1FX *)self;
	ss_efx_mono_mix_free(&e->mix);
	ss_efx_compressor_free(&e->comp);
	ss_lofi_quantizer_free(&e->quantizer);
	ss_gs_delay_free(&e->dryLine);
	free(e);
}

SS_InsertionProcessor *ss_insertion_lo_fi_1_create(uint32_t type,
	uint32_t sample_rate, uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_LoFi1FX *e = (SS_LoFi1FX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = lf1_process;
	e->base.set_parameter = lf1_set_param;
	e->base.set_control = lf1_set_control;
	e->base.reset = lf1_reset;
	e->base.free = lf1_free;
	const double sr = (double)sample_rate;
	ss_efx_mono_mix_init(&e->mix, sr);
	ss_efx_compressor_init(&e->comp, sr, 0.001);
	/* The compressor runs on its own defaults: sustain 72, attack 100 (the
	 * Compressor type's parameters 1 and 2), which update never touches. */
	ss_efx_compressor_set_recovery_rate(&e->comp, ss_efx_recovery_rate(72));
	ss_efx_compressor_set_makeup(&e->comp, ss_efx_detector_gain(100));
	ss_gs_fo_init(&e->dcBlocker, sr);
	ss_gs_fo_highpass(&e->dcBlocker, SS_GS_DC_BLOCKER_HZ);
	ss_gs_fo_init(&e->lowPass, sr);
	ss_lofi_quantizer_init(&e->quantizer, sr);
	ss_gs_fo_init(&e->highPass, sr);
	ss_efx_biquad_init(&e->dip, sr);
	ss_efx_shelf_eq_init(&e->shelves, sr);
	ss_efx_mono_pan_init(&e->pan, sr);
	ss_gs_delay_init(&e->dryLine, (unsigned)e->quantizer.latency);
	memset(e->param_max, 0x7f, sizeof(e->param_max));
	e->param_max[0] = 5;
	e->param_max[1] = 8;
	e->param_max[2] = 5;
	lf1_reset(&e->base);
	return &e->base;
}
