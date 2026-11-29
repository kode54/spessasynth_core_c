/**
 * reverb.c
 * The default GS reverb, modeled on the Sound Canvas (as Sound Canvas VA
 * runs it). Port of upstream effects/gs/implementation/reverb.ts: a mono
 * input through a DC blocker and PRE-LPF into a pre delay, a diffuser of
 * four Schroeder allpasses, then two independent tanks (allpass, delay,
 * allpass, delay, a damping low pass and the time gain back to the start).
 * The stereo image comes from the output taps alone, four per side. The
 * two delay characters are a single feedback delay line. Character 8 is the
 * pre v4.4.11 GS reverb: it bypasses all of that and runs dattorro.c as is.
 *
 * Delays are the 32 kHz sample counts of the Sound Canvas, rounded to whole
 * samples at the host rate. Only whole-sample reads are used here.
 */

#define _USE_MATH_DEFINES
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#if __has_include(<spessasynth_core/spessasynth.h>)
#include <spessasynth_core/reverb.h>
#include <spessasynth_core/dattorro.h>
#else
#include "spessasynth/synthesizer/dsp/reverb.h"
#include "spessasynth/synthesizer/dsp/dattorro.h"
#endif

#define HARDWARE_RATE 32000.0
#define DAMP_BRIGHT (1.0 / 8.0)
#define DAMP_MEDIUM (2.0 / 8.0)
#define DAMP_DARK (31.0 / 64.0)
#define DAMPING_GAIN (-0.55)
#define ALLPASS_GAIN 0.5
#define LEVEL_UNITY 64.0
#define FEEDBACK_LIMIT (380.0 / 256.0)
#define TIME_AT_LIMIT 108.0
#define DELAY_BASE 13
#define DELAY_STEP 112
#define DELAY_FEEDBACK_GAIN (-31.0 / 63.0)
#define DC_BLOCKER_HZ 19.88
#define FLUSH 1e-30
#define MAX_PRE_DELAY 127

/* ── Delay line (whole-sample reads) ─────────────────────────────────────── */

typedef struct { float *buf; unsigned mask, pos; } GSDelay;

static void gs_delay_init(GSDelay *d, unsigned maxDelay) {
	unsigned size = 2;
	while(size < maxDelay + 11) size *= 2;
	d->buf = (float *)calloc(size, sizeof(float));
	d->mask = size - 1;
	d->pos = 0;
}
static void gs_delay_free(GSDelay *d) { free(d->buf); d->buf = NULL; }
static void gs_delay_write(GSDelay *d, float x) {
	d->pos = (d->pos + 1) & d->mask;
	d->buf[d->pos] = x;
}
static float gs_delay_read(const GSDelay *d, unsigned delay) {
	return d->buf[(d->pos - delay) & d->mask];
}
static void gs_delay_clear(GSDelay *d) {
	if(d->buf) memset(d->buf, 0, (size_t)(d->mask + 1) * sizeof(float));
}

/* ── First order section (bilinear) ──────────────────────────────────────── */

typedef struct { double b0, b1, a1, x1, y1, sr; } GSFO;

static void gs_fo_init(GSFO *f, double sr) {
	f->b0 = 1; f->b1 = 0; f->a1 = 0; f->x1 = 0; f->y1 = 0; f->sr = sr;
}
static void gs_fo_set(GSFO *f, double b0, double b1, double a1) {
	f->b0 = b0; f->b1 = b1; f->a1 = a1;
}
static double gs_prewarp(double freq, double sr) {
	return tan(M_PI * fmin(freq, sr * 0.49) / sr);
}
static void gs_fo_highpass(GSFO *f, double freq) {
	const double t = gs_prewarp(freq, f->sr);
	const double b = 1.0 / (1 + t);
	gs_fo_set(f, b, -b, (1 - t) / (1 + t));
}
static void gs_fo_damp_pole(GSFO *f, double pole) {
	const double scale = HARDWARE_RATE / f->sr;
	const double gain = (1 - pole) / (1 + pole);
	const double k = gain, zero = scale, p = gain * scale;
	gs_fo_set(f, (k * (1 + zero)) / (1 + p), (k * (zero - 1)) / (1 + p), (1 - p) / (1 + p));
}
static void gs_fo_off(GSFO *f) { gs_fo_set(f, 1, 0, 0); }
static float gs_fo_process(GSFO *f, float x) {
	double y = f->b0 * x + f->b1 * f->x1 + f->a1 * f->y1;
	if(fabs(y) < FLUSH) y = 0;
	f->x1 = x; f->y1 = y;
	return (float)y;
}
static void gs_fo_clear(GSFO *f) { f->x1 = 0; f->y1 = 0; }

/* ── Send input (DC blocker + PRE-LPF) ───────────────────────────────────── */

typedef struct { GSFO dc, lp; } GSSend;

static void gs_send_init(GSSend *s, double sr) {
	gs_fo_init(&s->dc, sr);
	gs_fo_highpass(&s->dc, DC_BLOCKER_HZ);
	gs_fo_init(&s->lp, sr);
	gs_fo_off(&s->lp);
}
static void gs_send_pre_lp(GSSend *s, int value) {
	if(value <= 0) gs_fo_off(&s->lp);
	else gs_fo_damp_pole(&s->lp, (double)(value < 7 ? value : 7) / 8.0);
}
static float gs_send_process(GSSend *s, float x) {
	return gs_fo_process(&s->lp, gs_fo_process(&s->dc, x));
}
static void gs_send_clear(GSSend *s) { gs_fo_clear(&s->dc); gs_fo_clear(&s->lp); }

/* ── Schroeder allpass ───────────────────────────────────────────────────── */

typedef struct { GSDelay line; double gain; unsigned delay; } GSAllpass;

static void gs_ap_init(GSAllpass *a, unsigned maxDelay) {
	gs_delay_init(&a->line, maxDelay);
	a->gain = ALLPASS_GAIN;
	a->delay = 0;
}
static void gs_ap_set_length(GSAllpass *a, unsigned samples) {
	a->delay = samples - 1;
}
static float gs_ap_process(GSAllpass *a, float x) {
	const float delayed = gs_delay_read(&a->line, a->delay);
	const float w = (float)(x - a->gain * delayed);
	gs_delay_write(&a->line, w);
	return (float)(delayed + a->gain * w);
}

/* ── Reverb tank ─────────────────────────────────────────────────────────── */

typedef struct {
	int allpass1, delay1, allpass2, delay2;
	double damping;
} TankSetup;

typedef struct {
	GSAllpass ap1, ap2;
	GSDelay d1, d2;
	GSFO damping;
	unsigned d1len, d2len;
} GSTank;

static unsigned to_host(int samples, double step) {
	const long v = lround((double)samples * step);
	return v < 1 ? 1u : (unsigned)v;
}
static void gs_tank_init(GSTank *t, double sr, unsigned maxAp1, unsigned maxD1,
                         unsigned maxAp2, unsigned maxD2, double step) {
	gs_ap_init(&t->ap1, (unsigned)ceil(maxAp1 * step));
	gs_delay_init(&t->d1, (unsigned)ceil(maxD1 * step));
	gs_ap_init(&t->ap2, (unsigned)ceil(maxAp2 * step));
	gs_delay_init(&t->d2, (unsigned)ceil(maxD2 * step));
	gs_fo_init(&t->damping, sr);
	t->d1len = 1; t->d2len = 1;
}
static void gs_tank_setup(GSTank *t, const TankSetup *s, double step) {
	gs_ap_set_length(&t->ap1, to_host(s->allpass1, step));
	t->d1len = to_host(s->delay1, step);
	gs_ap_set_length(&t->ap2, to_host(s->allpass2, step));
	t->d2len = to_host(s->delay2, step);
	gs_fo_damp_pole(&t->damping, s->damping);
}
static void gs_tank_process(GSTank *t, float x, double feedback) {
	const float end = gs_delay_read(&t->d2, t->d2len - 1);
	const float middle = gs_delay_read(&t->d1, t->d1len - 1);
	gs_delay_write(&t->d1, gs_ap_process(&t->ap1, (float)(x + feedback * gs_fo_process(&t->damping, end))));
	gs_delay_write(&t->d2, gs_ap_process(&t->ap2, middle));
}
static void gs_tank_clear(GSTank *t) {
	gs_delay_clear(&t->ap1.line); gs_delay_clear(&t->d1);
	gs_delay_clear(&t->ap2.line); gs_delay_clear(&t->d2);
	gs_fo_clear(&t->damping);
}
static void gs_tank_free(GSTank *t) {
	gs_delay_free(&t->ap1.line); gs_delay_free(&t->d1);
	gs_delay_free(&t->ap2.line); gs_delay_free(&t->d2);
}

/* ── Characters (Sound Canvas VA setups) ─────────────────────────────────── */

/* Line indices: diffuser 0-3, left ap1/d1/ap2/d2 = 4-7, right = 8-11. */
enum {
	L_D1, L_D2, L_D3, L_D4,
	L_LA1, L_LD1, L_LA2, L_LD2,
	L_RA1, L_RD1, L_RA2, L_RD2
};

typedef struct { int line, delay; } Tap;
typedef struct {
	double inputGain;
	int diffuser[4];
	bool diffuser4Allpass;
	TankSetup left, right;
	Tap outLeft[4], outRight[4];
} ReverbCharacter;

#define SMALL_DIFFUSER {323, 239, 143, 1}
#define SMALL_LEFT {247, 827, 506, 1695, 0}
#define SMALL_RIGHT {267, 895, 467, 1565, 0}
#define MEDIUM_DIFFUSER {917, 378, 111, 77}
#define MEDIUM_LEFT {666, 1914, 814, 2340, 0}
#define MEDIUM_RIGHT {743, 2137, 782, 2249, 0}
#define MEDIUM_TAPS_LEFT {{L_D4, 20}, {L_LD2, 585}, {L_RD1, 478}, {L_RD2, 562}}
#define MEDIUM_TAPS_RIGHT {{L_D4, 20}, {L_LD2, 1895}, {L_RD1, 1550}, {L_RD2, 1821}}

static const ReverbCharacter CHARACTERS[6] = {
	{ /* Room 1 */ 1.0 / 8, SMALL_DIFFUSER, false,
	  {247, 827, 506, 1695, DAMP_MEDIUM}, {267, 895, 467, 1565, DAMP_DARK},
	  {{L_LA1, 0}, {L_LD2, 942}, {L_RD1, 150}, {L_RD2, 261}},
	  {{L_LA1, 0}, {L_LD2, 283}, {L_RD1, 497}, {L_RD2, 869}} },
	{ /* Room 2 */ 1.0 / 8, MEDIUM_DIFFUSER, false,
	  {666, 1914, 814, 2340, DAMP_BRIGHT}, {743, 2137, 782, 2249, DAMP_DARK},
	  MEDIUM_TAPS_LEFT, MEDIUM_TAPS_RIGHT },
	{ /* Room 3 */ 1.0 / 8, MEDIUM_DIFFUSER, false,
	  {666, 1914, 814, 2340, DAMP_DARK}, {743, 2137, 782, 2249, DAMP_DARK},
	  MEDIUM_TAPS_LEFT, MEDIUM_TAPS_RIGHT },
	{ /* Hall 1 */ 1.0 / 4, MEDIUM_DIFFUSER, false,
	  {666, 1914, 814, 2340, DAMP_DARK}, {743, 2137, 782, 2249, DAMP_DARK},
	  {{L_LD1, 1550}, {L_LD2, 1895}, {L_RD1, 534}, {L_RD2, 562}},
	  {{L_LD1, 478}, {L_LD2, 585}, {L_RD1, 1730}, {L_RD2, 1821}} },
	{ /* Hall 2 */ 1.0 / 8, {926, 381, 112, 1}, true,
	  {774, 2227, 950, 2731, DAMP_DARK}, {860, 2474, 909, 1989, DAMP_DARK},
	  {{L_LD1, 1803}, {L_LD2, 2212}, {L_RD1, 618}, {L_RD2, 384}},
	  {{L_LD1, 556}, {L_LD2, 682}, {L_RD1, 2003}, {L_RD2, 1734}} },
	{ /* Plate */ 1.0 / 8, SMALL_DIFFUSER, true,
	  {247, 827, 506, 1695, DAMP_BRIGHT}, {267, 895, 467, 1565, DAMP_MEDIUM},
	  {{L_LD1, 459}, {L_LD2, 942}, {L_RD1, 150}, {L_RD2, 261}},
	  {{L_LD1, 138}, {L_LD2, 283}, {L_RD1, 497}, {L_RD2, 869}} }
};

#define CHARACTER_DELAY 6
#define CHARACTER_PANNING_DELAY 7
/* The pre v4.4.11 GS Reverb (a SpessaSynth extension). */
#define CHARACTER_DATTORRO 8

/* The pre v4.4.11 GS Reverb's output gain per LEVEL step.
 * It is tuned without the gain of the GS sends (upstream GS_SENDS_GAIN),
 * so we take it out. */
#define DATTORRO_LEVEL_GAIN (1.0 / (345.0 * 1.2))

/* ── The reverb ──────────────────────────────────────────────────────────── */

typedef struct {
	unsigned char level, preLowpass, character, time, delayFeedback, preDelayTime;
} SS_ReverbParams;

struct SS_Reverb {
	SS_ReverbParams parameters;
	double sampleRate, step;
	GSSend input;
	GSDelay preDelay;
	GSAllpass diffuser[4];
	GSTank left, right;
	GSDelay *lines[12];
	GSDelay *taps[8];
	unsigned tapDelays[8];
	GSDelay delayLine;
	double inputGain, timeGain, outputGain;
	unsigned preDelaySamples;
	bool delayCharacter, panning;
	unsigned delaySamples, delayHalfSamples;
	double delayFeedbackGain;
	unsigned maxBufferSize;
	SS_DattorroReverb *dattorro;
};

static void reverb_clear_lines(SS_Reverb *r) {
	gs_send_clear(&r->input);
	gs_delay_clear(&r->preDelay);
	for(int i = 0; i < 4; i++) gs_delay_clear(&r->diffuser[i].line);
	gs_tank_clear(&r->left);
	gs_tank_clear(&r->right);
	gs_delay_clear(&r->delayLine);
	ss_dattorro_reverb_clear(r->dattorro);
}

SS_Reverb *ss_reverb_create(double sampleRate, int maxBufferSize) {
	SS_Reverb *r = (SS_Reverb *)calloc(1, sizeof(*r));
	if(!r) return NULL;
	r->sampleRate = sampleRate;
	r->step = sampleRate / HARDWARE_RATE;
	r->maxBufferSize = (unsigned)maxBufferSize;
	const double step = r->step;

	/* Longest line each character needs. */
	int maxDiff[4] = {0, 0, 0, 0};
	int maxAp1 = 0, maxD1 = 0, maxAp2 = 0, maxD2 = 0;
	for(int c = 0; c < 6; c++) {
		const ReverbCharacter *ch = &CHARACTERS[c];
		for(int s = 0; s < 4; s++)
			if(ch->diffuser[s] > maxDiff[s]) maxDiff[s] = ch->diffuser[s];
		const TankSetup *tanks[2] = {&ch->left, &ch->right};
		for(int t = 0; t < 2; t++) {
			if(tanks[t]->allpass1 > maxAp1) maxAp1 = tanks[t]->allpass1;
			if(tanks[t]->delay1 > maxD1) maxD1 = tanks[t]->delay1;
			if(tanks[t]->allpass2 > maxAp2) maxAp2 = tanks[t]->allpass2;
			if(tanks[t]->delay2 > maxD2) maxD2 = tanks[t]->delay2;
		}
	}

	gs_send_init(&r->input, sampleRate);
	gs_delay_init(&r->preDelay, (unsigned)ceil(MAX_PRE_DELAY * sampleRate / 1000.0));
	for(int s = 0; s < 4; s++)
		gs_ap_init(&r->diffuser[s], (unsigned)ceil(maxDiff[s] * step));
	gs_tank_init(&r->left, sampleRate, maxAp1, maxD1, maxAp2, maxD2, step);
	gs_tank_init(&r->right, sampleRate, maxAp1, maxD1, maxAp2, maxD2, step);
	gs_delay_init(&r->delayLine, (unsigned)ceil((DELAY_BASE + DELAY_STEP * 127) * step));
	r->dattorro = ss_dattorro_reverb_create(sampleRate);

	r->lines[0] = &r->diffuser[0].line;
	r->lines[1] = &r->diffuser[1].line;
	r->lines[2] = &r->diffuser[2].line;
	r->lines[3] = &r->diffuser[3].line;
	r->lines[4] = &r->left.ap1.line;
	r->lines[5] = &r->left.d1;
	r->lines[6] = &r->left.ap2.line;
	r->lines[7] = &r->left.d2;
	r->lines[8] = &r->right.ap1.line;
	r->lines[9] = &r->right.d1;
	r->lines[10] = &r->right.ap2.line;
	r->lines[11] = &r->right.d2;
	for(int i = 0; i < 8; i++) r->taps[i] = r->lines[0];

	ss_reverb_reset(r);
	return r;
}

/* DefaultGSReverb.reset(): clears every line (the whole wet tail dies) and
 * restores the parameter defaults. */
void ss_reverb_reset(SS_Reverb *r) {
	if(!r) return;
	reverb_clear_lines(r);
	ss_reverb_set_level(r, (unsigned char)LEVEL_UNITY);
	r->parameters.preLowpass = 0;
	gs_send_pre_lp(&r->input, 0);
	r->parameters.character = 0;
	ss_reverb_set_character(r, 0);
	r->parameters.time = 0;
	ss_reverb_set_time(r, 0);
	r->parameters.delayFeedback = 0;
	ss_reverb_set_delay_feedback(r, 0);
	r->parameters.preDelayTime = 0;
	ss_reverb_set_pre_delay_time(r, 0);
}

void ss_reverb_clear(SS_Reverb *r) {
	if(r) reverb_clear_lines(r);
}

void ss_reverb_free(SS_Reverb *r) {
	if(!r) return;
	gs_delay_free(&r->preDelay);
	for(int i = 0; i < 4; i++) gs_delay_free(&r->diffuser[i].line);
	gs_tank_free(&r->left);
	gs_tank_free(&r->right);
	gs_delay_free(&r->delayLine);
	ss_dattorro_reverb_free(r->dattorro);
	free(r);
}

void ss_reverb_set_level(SS_Reverb *r, unsigned char level) {
	if(!r) return;
	r->parameters.level = level;
	r->outputGain = (double)level / LEVEL_UNITY;
	r->dattorro->gain = (double)level * DATTORRO_LEVEL_GAIN;
}

void ss_reverb_set_delay_feedback(SS_Reverb *r, unsigned char delayFeedback) {
	if(!r) return;
	r->parameters.delayFeedback = delayFeedback;
	r->delayFeedbackGain = DELAY_FEEDBACK_GAIN * fmin((double)delayFeedback / 64.0, FEEDBACK_LIMIT);
}

void ss_reverb_set_character(SS_Reverb *r, unsigned char character) {
	if(!r) return;
	if(character != r->parameters.character) reverb_clear_lines(r);
	r->parameters.character = character;
	r->delayCharacter = (character == CHARACTER_DELAY || character == CHARACTER_PANNING_DELAY);
	r->panning = (character == CHARACTER_PANNING_DELAY);

	const ReverbCharacter *c = character < 6 ? &CHARACTERS[character] : &CHARACTERS[0];
	const double step = r->step;
	for(int s = 0; s < 4; s++)
		gs_ap_set_length(&r->diffuser[s], to_host(c->diffuser[s], step));
	r->diffuser[3].gain = c->diffuser4Allpass ? ALLPASS_GAIN : 0.0;
	gs_tank_setup(&r->left, &c->left, step);
	gs_tank_setup(&r->right, &c->right, step);
	for(int i = 0; i < 8; i++) {
		const Tap *t = i < 4 ? &c->outLeft[i] : &c->outRight[i - 4];
		r->taps[i] = r->lines[t->line];
		r->tapDelays[i] = (unsigned)lround((double)t->delay * step);
	}
	r->inputGain = c->inputGain;
}

void ss_reverb_set_time(SS_Reverb *r, unsigned char time) {
	if(!r) return;
	r->parameters.time = time;
	double v = time > 127 ? 127 : time;
	r->timeGain = FEEDBACK_LIMIT * fmin(v, TIME_AT_LIMIT) / TIME_AT_LIMIT;
	r->dattorro->decay = 1.2 * (0.05 + (0.65 * v) / 127.0);
	r->delaySamples = to_host(DELAY_BASE + DELAY_STEP * (int)v, r->step);
	r->delayHalfSamples = to_host(DELAY_BASE + (DELAY_STEP / 2) * (int)v, r->step);
}

void ss_reverb_set_pre_delay_time(SS_Reverb *r, unsigned char preDelayTime) {
	if(!r) return;
	r->parameters.preDelayTime = preDelayTime;
	double v = preDelayTime > MAX_PRE_DELAY ? MAX_PRE_DELAY : preDelayTime;
	r->preDelaySamples = (unsigned)lround(v * r->sampleRate / 1000.0);
	r->dattorro->preDelay = r->preDelaySamples;
}

void ss_reverb_set_pre_lowpass(SS_Reverb *r, unsigned char preLowpass) {
	if(!r) return;
	r->parameters.preLowpass = preLowpass;
	gs_send_pre_lp(&r->input, preLowpass);
	double v = preLowpass > 7 ? 7 : preLowpass;
	r->dattorro->preLPF = fmin(1.0, 0.2 + (7.0 - v) / 14.0);
}

void ss_reverb_set_macro(SS_Reverb *r, unsigned char value) {
	if(!r) return;
	if(value > 8) return; // Invalid macros are ignored (upstream warns here)
	/* SC-8850 manual page 81 */
	ss_reverb_set_level(r, 64);
	ss_reverb_set_pre_delay_time(r, 0);
	ss_reverb_set_character(r, value);
	switch(value) {
		case 0: /* Room1 */
			ss_reverb_set_pre_lowpass(r, 3);
			ss_reverb_set_time(r, 80);
			ss_reverb_set_delay_feedback(r, 0);
			ss_reverb_set_pre_delay_time(r, 0);
			break;
		case 1: /* Room2 */
			ss_reverb_set_pre_lowpass(r, 4);
			ss_reverb_set_time(r, 56);
			ss_reverb_set_delay_feedback(r, 0);
			break;
		case 2: /* Room3 */
			ss_reverb_set_pre_lowpass(r, 0);
			ss_reverb_set_time(r, 72);
			ss_reverb_set_delay_feedback(r, 0);
			break;
		case 3: /* Hall1 */
			ss_reverb_set_pre_lowpass(r, 4);
			ss_reverb_set_time(r, 72);
			ss_reverb_set_delay_feedback(r, 0);
			break;
		case 4: /* Hall2 */
			ss_reverb_set_pre_lowpass(r, 0);
			ss_reverb_set_time(r, 64);
			ss_reverb_set_delay_feedback(r, 0);
			break;
		case 5: /* Plate */
			ss_reverb_set_pre_lowpass(r, 0);
			ss_reverb_set_time(r, 88);
			ss_reverb_set_delay_feedback(r, 0);
			break;
		case 6: /* Delay */
			ss_reverb_set_pre_lowpass(r, 0);
			ss_reverb_set_time(r, 32);
			ss_reverb_set_delay_feedback(r, 40);
			break;
		case 7: /* Panning delay */
			ss_reverb_set_pre_lowpass(r, 0);
			ss_reverb_set_time(r, 64);
			ss_reverb_set_delay_feedback(r, 32);
			break;
		case 8: /* Spessa 1: Hall 2 with the pre v4.4.11 GS reverb */
			ss_reverb_set_pre_lowpass(r, 0);
			ss_reverb_set_time(r, 64);
			ss_reverb_set_delay_feedback(r, 0);
			break;
		default:
			return;
	}
}

void ss_reverb_process(SS_Reverb *r, const float *input,
                       float *outputL, float *outputR, int sample_count) {
	if(!r) return;
	if(r->parameters.character == CHARACTER_DATTORRO) {
		/* Pre v4.4.11 GS reverb: process as is. */
		ss_dattorro_reverb_process(r->dattorro, input, outputL, outputR, 0, sample_count);
		return;
	}
	const double outputGain = r->outputGain;
	const unsigned preDelaySamples = r->preDelaySamples;

	if(r->delayCharacter) {
		const unsigned delaySamples = r->delaySamples;
		const unsigned delayHalfSamples = r->delayHalfSamples;
		const double fb = r->delayFeedbackGain;
		const bool panning = r->panning;
		for(int i = 0; i < sample_count; i++) {
			gs_delay_write(&r->preDelay, gs_send_process(&r->input, input[i]));
			const float echo = gs_delay_read(&r->delayLine, delaySamples - 1);
			gs_delay_write(&r->delayLine,
			               (float)(gs_delay_read(&r->preDelay, preDelaySamples) + fb * echo));
			outputL[i] += (float)(outputGain * (panning ? gs_delay_read(&r->delayLine, delayHalfSamples) : echo));
			outputR[i] += (float)(outputGain * echo);
		}
		return;
	}

	const double feedback = r->timeGain * DAMPING_GAIN;
	const double inputGain = r->inputGain;
	for(int i = 0; i < sample_count; i++) {
		gs_delay_write(&r->preDelay, (float)(inputGain * gs_send_process(&r->input, input[i])));
		float x = gs_delay_read(&r->preDelay, preDelaySamples);
		for(int s = 0; s < 4; s++) x = gs_ap_process(&r->diffuser[s], x);
		gs_tank_process(&r->left, x, feedback);
		gs_tank_process(&r->right, x, feedback);
		float outLeft = 0, outRight = 0;
		for(int t = 0; t < 4; t++) {
			outLeft += gs_delay_read(r->taps[t], r->tapDelays[t]);
			outRight += gs_delay_read(r->taps[t + 4], r->tapDelays[t + 4]);
		}
		outputL[i] += (float)(outLeft * outputGain);
		outputR[i] += (float)(outRight * outputGain);
	}
}