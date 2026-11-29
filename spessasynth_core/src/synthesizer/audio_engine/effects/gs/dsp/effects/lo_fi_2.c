/*
 * lo_fi_2.c
 * Lo-Fi 2 (0x0173) — the Sound Canvas VA model.  Port of upstream
 * effects/gs/implementation/dsp/effects/lo_fi_2.ts: per chain a DC blocker, a
 * cubic shaper, the Cut column's filter and the radio (detune 125 and up: one
 * sine at 1882 Hz modulating a faded signal with the radio noise), plus the
 * white, disc and hum sources, mixed with the input by the balance, then the
 * EQ.  Stereo runs a chain per side, mono one chain on L+R through the pan.
 * Parameters: 1 lo-fi type, 2 filter type (off, LPF, HPF), 3 cutoff (Cut
 * column), 4 radio detune, 5 radio noise level, 6 W/P select, 7 W/P low pass
 * (LPF column), 8 W/P level, 9 disc type (LP, EP, SP, RND), 10 disc low pass,
 * 11 disc level, 12 hum type (50, 60 Hz), 13 hum low pass, 14 hum level, 15
 * mono/stereo, 16 balance (the pan law), 17 low gain, 18 high gain, 19 pan
 * (mono only), 20 level.  EFX control source 1 modulates the detune, source 2
 * the balance.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../hardware.h"
#include "../blocks/first_order_filter.h"
#include "../blocks/mono_mix.h"
#include "../blocks/mono_pan.h"
#include "../blocks/noise_generator.h"
#include "../blocks/shelf_eq.h"

/* The chains run on the doubled input with the shared stage's 127/128 twice
 * (this type uses the alternate routing) and one more 127/128. */
#define LF2_INPUT_GAIN (2 * (127.0 / 128.0) * (127.0 / 128.0) * (127.0 / 128.0))

/* The output half: the shared stage halves the output again, with its last
 * 127/128 (the chains' own 127/128 is not part of the stage). */
#define LF2_OUTPUT_GAIN (SS_EFX_STAGE_GAIN * 127.0 / 128.0 / LF2_INPUT_GAIN)

/* The shaper per Lo-Fi type (1-6): a x + b saturate(4 x abs(x)) +
 * c saturate(16 x^3) over 128, per chain (the hardware's tables differ by a
 * step here and there). Type 1 is linear, 6 the hardest. */
static const double LF2_SHAPES[2][6][3] = {
	{ { 92, 0, 0 }, { 72, 23, 3 }, { 66, 19, 12 },
	  { 55, 26, 17 }, { 37, 37, 37 }, { 38, 75, 15 } },
	{ { 92, 0, 0 }, { 73, 22, 4 }, { 67, 18, 13 },
	  { 56, 25, 18 }, { 38, 36, 38 }, { 39, 74, 16 } }
};

/* The radio's modulator (the SC-88Pro's, from detune 125): one sine at
 * 32000 / 17 Hz, its amplitude and its noise's gain after its low pass. */
#define RADIO_HZ (SS_GS_HARDWARE_RATE / 17.0)
#define RADIO_DEPTH 0.156
#define RADIO_NOISE_GAIN 0.078

/* One chain: DC blocker, shaper, x 2 into the filter. */
typedef struct {
	SS_GSFirstOrder dcBlocker, filter;
	double a, b, c;
	double dry;
} LF2_Chain;

static void lf2_chain_init(LF2_Chain *c, double sr) {
	ss_gs_fo_init(&c->dcBlocker, sr);
	ss_gs_fo_highpass(&c->dcBlocker, SS_GS_DC_BLOCKER_HZ);
	ss_gs_fo_init(&c->filter, sr);
	c->a = LF2_SHAPES[0][0][0] / 128.0;
	c->b = LF2_SHAPES[0][0][1] / 128.0;
	c->c = LF2_SHAPES[0][0][2] / 128.0;
}

/** @param shape The shaper's a, b and c bytes.
 *  @param type The filter type (0 off, 1 LPF, 2 HPF).
 *  @param cutoff The Cut column value. */
static void lf2_chain_set(LF2_Chain *c, const double *shape, int type, int cutoff) {
	c->a = shape[0] / 128.0;
	c->b = shape[1] / 128.0;
	c->c = shape[2] / 128.0;
	if(type == 1) ss_gs_column_low_pass(&c->filter, cutoff, false);
	else if(type == 2) ss_gs_column_high_pass(&c->filter, cutoff);
	else ss_gs_fo_gain(&c->filter, 127.0 / 128.0);
}

static double lf2_chain_process(LF2_Chain *c, double x) {
	const double h = c->dry = ss_efx_saturate(ss_gs_fo_process(&c->dcBlocker, (float)x));
	const double y = ss_efx_saturate(c->a * h
		+ c->b * ss_efx_saturate(4 * h * fabs(h))
		+ c->c * ss_efx_saturate(16 * h * h * h));
	return ss_efx_saturate((127.0 / 128.0) * ss_efx_saturate(
		ss_gs_fo_process(&c->filter, (float)ss_efx_saturate(2 * y))));
}

static void lf2_chain_clear(LF2_Chain *c) {
	ss_gs_fo_clear(&c->dcBlocker);
	ss_gs_fo_clear(&c->filter);
	c->dry = 0;
}

typedef struct {
	SS_InsertionProcessor base;
	uint8_t parameters[20];
	uint8_t param_max[20];
	int8_t control[2];
	SS_EFXMonoMix mix;
	LF2_Chain chainL, chainR;
	SS_LoFiNoise noise;
	SS_GSFirstOrder radioNoise;
	SS_EFXShelfEQ shelvesL, shelvesR;
	SS_EFXMonoPan pan;
	/* The modulator's step, and the noise's spread at this rate: drawn per
	 * host sample, so scaled to the 32 kHz density under its low pass. */
	double radioStep, radioSpread;
	/* The radio's noise of this sample (radio() returns the modulator). */
	double radioNoiseValue;
	bool stereo, radioOn;
	double detune, noiseLevel, radioPhase;
	int32_t seed;
	double dry, wet, gain;
} SS_LoFi2FX;

static const uint8_t LF2_DEFAULTS[20] = {
	0x01, 0x01, 0x24, 0x00, 0x40, 0x01, 0x7f, 0x00, 0x00, 0x7f,
	0x00, 0x00, 0x7f, 0x00, 0x01, 0x7f, 0x40, 0x40, 0x40, 0x7f
};

static int lf2_controlled(const SS_LoFi2FX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

static void lf2_update(SS_LoFi2FX *e) {
	const uint8_t *p = e->parameters;
	lf2_chain_set(&e->chainL, &LF2_SHAPES[0][p[0]][0], p[1], p[2]);
	lf2_chain_set(&e->chainR, &LF2_SHAPES[1][p[0]][0], p[1], p[2]);
	const int detune = lf2_controlled(e, 0, 3);
	e->detune = detune / 128.0;
	/* The SC-88Pro only modulates from 125 on, SC-VA sweeps two oscillators
	 * with the detune. */
	e->radioOn = detune >= 125;
	e->noiseLevel = p[4] / 128.0;
	ss_lofi_noise_set_white(&e->noise, p[5] == 1, p[6], ss_efx_level_gain(p[7]));
	ss_lofi_noise_set_disc(&e->noise, p[8], p[9], ss_efx_level_gain(p[10]));
	ss_lofi_noise_set_hum(&e->noise, p[11], p[12], ss_efx_level_gain(p[13]));
	e->stereo = p[14] == 1;
	const int balance = lf2_controlled(e, 1, 15);
	e->dry = ss_efx_pan_left(balance);
	e->wet = ss_efx_pan_right(balance);
	const double lowGain = ss_efx_shelf_gain(p[16]);
	const double highGain = ss_efx_shelf_gain(p[17]);
	ss_efx_shelf_eq_set_low(&e->shelvesL, SS_EFX_SHELF_LOW_200, lowGain);
	ss_efx_shelf_eq_set_high(&e->shelvesL, SS_EFX_SHELF_HIGH_4K, highGain);
	ss_efx_shelf_eq_set_low(&e->shelvesR, SS_EFX_SHELF_LOW_200, lowGain);
	ss_efx_shelf_eq_set_high(&e->shelvesR, SS_EFX_SHELF_HIGH_4K, highGain);
	const double level = ss_efx_level_gain(p[19]) * LF2_OUTPUT_GAIN;
	ss_efx_mono_pan_set(&e->pan, p[18], level);
	/* Mono has the level in the pan. */
	e->gain = e->stereo ? level : 1;
}

static void lf2_clear(SS_LoFi2FX *e) {
	ss_efx_mono_mix_clear(&e->mix);
	lf2_chain_clear(&e->chainL);
	lf2_chain_clear(&e->chainR);
	ss_lofi_noise_clear(&e->noise);
	ss_gs_fo_clear(&e->radioNoise);
	ss_efx_shelf_eq_clear(&e->shelvesL);
	ss_efx_shelf_eq_clear(&e->shelvesR);
	ss_efx_mono_pan_clear(&e->pan);
	e->radioPhase = 0;
	e->seed = 7;
}

/* Steps the radio's modulator and noise, returns the modulator. */
static double lf2_radio(SS_LoFi2FX *e) {
	if(!e->radioOn) return 0;
	e->radioPhase += e->radioStep;
	if(e->radioPhase >= 1) e->radioPhase -= 1;
	e->seed = (int32_t)((uint32_t)e->seed * 1664525u + 1013904223u);
	/* A noise of mean -0.27 and RMS 0.49 like the chaotic map (at 32 kHz),
	 * then the 3.68 kHz low pass. */
	e->radioNoiseValue = RADIO_NOISE_GAIN * ss_gs_fo_process(&e->radioNoise,
		(float)(e->radioSpread * ((double)e->seed / 2147483648.0) - 0.27));
	return RADIO_DEPTH * sin(2 * M_PI * e->radioPhase);
}

/** The radio: below detune 125 a crossfade to silence, from 125 the modulator
 *  on the faded signal and the noise.
 *  @param modulator The modulator's sample. */
static double lf2_tune(const SS_LoFi2FX *e, double x, double modulator) {
	const double faded = (1 - e->detune) * x;
	return e->radioOn
		? faded + e->detune
			* ss_efx_saturate(4 * modulator * (faded + e->noiseLevel * e->radioNoiseValue))
		: faded;
}

static void lf2_process(SS_InsertionProcessor *self,
	const float *iL, const float *iR,
	float *oL, float *oR,
	float *oRev, float *oCho, float *oDel,
	int start, int n) {
	SS_LoFi2FX *e = (SS_LoFi2FX *)self;
	const double rev = self->send_level_to_reverb;
	const double cho = self->send_level_to_chorus;
	const double del = self->send_level_to_delay;
	const double dry = e->dry, wet = e->wet, gain = e->gain;
	for(int i = 0; i < n; i++) {
		const double noise = ss_lofi_noise_process(&e->noise);
		const double radio = lf2_radio(e);
		double ol, or;
		if(e->stereo) {
			const double l = lf2_tune(e,
				lf2_chain_process(&e->chainL, iL[i] * LF2_INPUT_GAIN), radio);
			const double r = lf2_tune(e,
				lf2_chain_process(&e->chainR, iR[i] * LF2_INPUT_GAIN), radio);
			ol = ss_efx_shelf_eq_process(&e->shelvesL,
				wet * ss_efx_saturate(l + noise) + dry * e->chainL.dry) * gain;
			or = ss_efx_shelf_eq_process(&e->shelvesR,
				wet * ss_efx_saturate(r + noise) + dry * e->chainR.dry) * gain;
		} else {
			const double x = ss_efx_mono_mix_process(&e->mix, iL[i], iR[i])
				* LF2_INPUT_GAIN;
			const double y = lf2_tune(e, lf2_chain_process(&e->chainL, x), radio);
			ss_efx_mono_pan_process(&e->pan, ss_efx_shelf_eq_process(&e->shelvesL,
				wet * ss_efx_saturate(y + noise) + dry * e->chainL.dry));
			ol = e->pan.left;
			or = e->pan.right;
		}
		oL[start + i] = (float)((double)oL[start + i] + ol);
		oR[start + i] = (float)((double)oR[start + i] + or);
		const double mono = (ol + or) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}

static void lf2_set_param(SS_InsertionProcessor *self, int p, int v) {
	SS_LoFi2FX *e = (SS_LoFi2FX *)self;
	/* EFX parameter 1 is 0x03 -> index 0. */
	const int idx = p - 0x03;
	if(idx < 0 || idx >= 20) return;
	if(v < 0 || v > e->param_max[idx]) return;
	e->parameters[idx] = (uint8_t)v;
	lf2_update(e);
}

static void lf2_set_control(SS_InsertionProcessor *self, int offset1, int offset2) {
	SS_LoFi2FX *e = (SS_LoFi2FX *)self;
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
	lf2_update(e);
}

static void lf2_reset(SS_InsertionProcessor *self) {
	SS_LoFi2FX *e = (SS_LoFi2FX *)self;
	memcpy(e->parameters, LF2_DEFAULTS, sizeof(LF2_DEFAULTS));
	lf2_clear(e);
	lf2_update(e);
}

static void lf2_free(SS_InsertionProcessor *self) {
	SS_LoFi2FX *e = (SS_LoFi2FX *)self;
	ss_efx_mono_mix_free(&e->mix);
	ss_efx_mono_pan_free(&e->pan);
	free(e);
}

SS_InsertionProcessor *ss_insertion_lo_fi_2_create(uint32_t type,
	uint32_t sample_rate, uint32_t max_buf_size) {
	(void)max_buf_size;
	SS_LoFi2FX *e = (SS_LoFi2FX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	e->base.type = type;
	e->base.process = lf2_process;
	e->base.set_parameter = lf2_set_param;
	e->base.set_control = lf2_set_control;
	e->base.reset = lf2_reset;
	e->base.free = lf2_free;
	const double sr = (double)sample_rate;
	ss_efx_mono_mix_init(&e->mix, sr);
	lf2_chain_init(&e->chainL, sr);
	lf2_chain_init(&e->chainR, sr);
	ss_lofi_noise_init(&e->noise, sr);
	/* The radio noise: a chaotic map through a one-pole of pole 0.5 at 32 kHz
	 * (3.68 kHz), like SCCore.dll. */
	ss_gs_fo_init(&e->radioNoise, sr);
	ss_gs_fo_damp_pole(&e->radioNoise, 0.5);
	ss_efx_shelf_eq_init(&e->shelvesL, sr);
	ss_efx_shelf_eq_init(&e->shelvesR, sr);
	ss_efx_mono_pan_init(&e->pan, sr);
	e->radioStep = RADIO_HZ / sr;
	/* RMS 0.49 from a uniform draw of -1 to 1, whose RMS is 1/sqrt(3). */
	e->radioSpread = 0.49 * sqrt(3 * (sr / SS_GS_HARDWARE_RATE));
	memset(e->param_max, 0x7f, sizeof(e->param_max));
	e->param_max[0] = 5;
	e->param_max[1] = 2;
	e->param_max[5] = 1;
	e->param_max[8] = 3;
	e->param_max[11] = 1;
	e->param_max[14] = 1;
	lf2_reset(&e->base);
	return &e->base;
}
