/*
 * early_reflections.c
 * Port of upstream effects/xg/implementation/dsp/effects/early_reflections.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "early_reflections.h"
#include "../blocks/tapped_line.h"
#include "../blocks/diffuser.h"
#include "../conversion.h"
#include "../../../dsp/first_order_filter.h"

#define REFLECTIONS 18
#define WET_LAG 1
#define LONGEST_STAGE 935
#define LONGEST_CROSS 128   /* CROSS_DELAYS[10] */

/* The reflection patterns: pairs of (delay at room size 1.0, level index). */
static const int P0[] = { 0,255,48,122,79,93,114,83,242,-95,269,68,295,63,374,100,467,-83,515,70,621,-60,696,79,776,68,886,59,1001,-62,1164,58,1252,56,1358,-53 };
static const int P1[] = { 0,255,97,132,202,108,321,-100,485,92,696,-88,868,-84,1071,78,1190,-74,1415,70,1631,66,1971,64,2138,-60,2257,62,2478,60,2659,58,2989,56,3400,54 };
static const int P2[] = { 0,255,463,112,727,92,1124,-116,1345,78,1653,84,1900,-72,2204,-88,2456,-64,2756,-70,3214,-78,3519,70,3752,60,3924,56,4136,-60,4506,-62,4775,56,4978,52 };
static const int P3[] = { 335,16,745,-18,1049,-19,1248,-22,1494,24,1741,26,1869,-28,2006,-30,2152,34,2301,38,2496,42,2610,-48,2690,50,2844,56,2994,65,3095,-93,3206,63,3394,255 };
static const int P4[] = { 17,48,26,53,44,52,61,57,74,58,88,56,97,66,132,69,149,72,167,80,185,78,220,88,238,99,269,103,313,123,343,140,383,255,406,122 };
static const int P5[] = { 66,22,198,24,427,-30,489,38,608,42,749,48,842,-56,1014,68,1106,60,1230,-72,1384,78,1499,117,1622,126,1777,255,1878,114,1997,90,2134,-68,2259,-66 };
static const int P6[] = { 0,255,463,112,727,92,1124,-116,1345,78,1653,84,1900,-72,2204,-88,2456,-64,2756,-70,3214,-78,3519,70,3752,60,3924,56,4136,-60 };
static const int P7[] = { 0,255,463,112,727,92,1124,-116,1345,78,1653,84,1900,-72,2204,-88,2456,-64,2756,-70,3214,-78,3519,80,3752,68,3924,98,4136,-77 };
static const int P8[] = { 262,13,325,-14,613,-15,682,-17,910,18,1178,20,1348,-22,1444,-24,1656,26,1962,28,2127,31,2270,-34,2488,37,2663,41,2844,46,3056,-51,3299,58,3741,255 };
static const int P9[] = { 335,15,745,-17,1049,-18,1248,-20,1494,23,1741,25,1869,-27,2006,-29,2152,33,2301,36,2496,40,2610,-46,2690,47,2844,53,2994,60,3095,-81,3206,79,3394,105 };
typedef struct { const int *data; int pairs; } Pattern;
static const Pattern PATTERNS[10] = {
	{P0,18},{P1,18},{P2,18},{P3,18},{P4,18},{P5,18},{P6,15},{P7,15},{P8,18},{P9,18}
};

/* Density stage sets: four (delay, allpass gain) stages. */
typedef struct { double delay, gain; } Stage;
static const Stage STAGES_PLATE[4] = { {864,0.54},{253,0.567},{380,0.633},{385,0.628} };
static const Stage STAGES_LARGE[4] = { {864,0.54},{935,0.613},{626,0.721},{630,0.719} };
static const Stage STAGES_SMALL[4] = { {253,0.567},{485,0.57},{308,0.584},{315,0.559} };
static const Stage STAGES_KARAOKE[4] = { {485,0.608},{603,0.56},{212,0.622},{327,0.627} };
static const Stage *ER_STAGES[10] = {
	STAGES_SMALL, STAGES_LARGE, STAGES_PLATE, STAGES_SMALL, STAGES_PLATE,
	STAGES_PLATE, STAGES_PLATE, STAGES_PLATE, STAGES_PLATE, STAGES_PLATE
};

/* Uniform band-limited flag for the cross (1 tap) lines. */
static const bool CROSS_BAND[1] = { true };

/* ── The reflection program base ─────────────────────────────────────────── */

typedef struct {
	SS_DSPFirstOrder highPass, lowPass, damping;
	SS_XGDiffuser inputStage1, inputStage2, outputStageLeft, outputStageRight;
	SS_XGTappedLine line;
} ReflectionCommon;

static void rc_init(ReflectionCommon *rc, double sr, SS_DSPDelayMemory *m,
                    unsigned taps, unsigned longest, bool bandLimited) {
	ss_dsp_fo_init(&rc->highPass, sr);
	ss_dsp_fo_init(&rc->lowPass, sr);
	ss_dsp_fo_init(&rc->damping, sr);
	ss_xg_diffuser_init(&rc->inputStage1, sr, m, LONGEST_STAGE, bandLimited);
	ss_xg_diffuser_init(&rc->inputStage2, sr, m, LONGEST_STAGE, bandLimited);
	ss_xg_diffuser_init(&rc->outputStageLeft, sr, m, LONGEST_STAGE, bandLimited);
	ss_xg_diffuser_init(&rc->outputStageRight, sr, m, LONGEST_STAGE, bandLimited);
	const bool *band = NULL;
	bool uniform[REFLECTIONS + 1];
	if(bandLimited) {
		for(unsigned i = 0; i < taps; i++) uniform[i] = true;
		band = uniform;
	}
	ss_xg_tapped_line_init(&rc->line, sr, m, taps, longest, NULL, 0, band);
}
static void rc_clear(ReflectionCommon *rc) {
	ss_dsp_fo_clear(&rc->highPass);
	ss_dsp_fo_clear(&rc->lowPass);
	ss_dsp_fo_clear(&rc->damping);
	ss_xg_diffuser_clear(&rc->inputStage1);
	ss_xg_diffuser_clear(&rc->inputStage2);
	ss_xg_diffuser_clear(&rc->outputStageLeft);
	ss_xg_diffuser_clear(&rc->outputStageRight);
	ss_xg_tapped_line_clear(&rc->line);
}
static void rc_free(ReflectionCommon *rc) { ss_xg_tapped_line_free(&rc->line); }
static void rc_update_common(ReflectionCommon *rc, int highPass, int lowPass,
                             const Stage *stages, int density, bool sameOutputDelays) {
	ss_dsp_fo_highpass(&rc->highPass, ss_xg_eq_frequency(highPass), 1);
	ss_dsp_fo_lowpass(&rc->lowPass, ss_xg_eq_frequency(lowPass), 1);
	ss_xg_diffuser_set(&rc->inputStage1, stages[0].delay, stages[0].gain, density >= 3);
	ss_xg_diffuser_set(&rc->inputStage2, stages[1].delay, stages[1].gain, density >= 2);
	ss_xg_diffuser_set(&rc->outputStageLeft, stages[2].delay, stages[2].gain, density >= 1);
	ss_xg_diffuser_set(&rc->outputStageRight,
	                   sameOutputDelays ? stages[2].delay : stages[3].delay,
	                   stages[3].gain, density >= 1);
}
static double rc_input(ReflectionCommon *rc, double l, double r) {
	return ss_xg_diffuser_process(&rc->inputStage2,
		ss_xg_diffuser_process(&rc->inputStage1,
			ss_dsp_fo_process(&rc->lowPass,
				ss_dsp_fo_process(&rc->highPass, 0.5 * (l + r)))));
}

/* ── EARLY REF / GATE REVERB / REVERSE GATE ──────────────────────────────── */

typedef struct {
	SS_XGEffect base;
	ReflectionCommon rc;
	int patternOffset;
	double gains[REFLECTIONS];
	SS_XGTappedLine crossLeft, crossRight;
	int reflectionCount;
	double feedback;
} EarlyReflection;

static const SS_XGParamRange ER_RANGES[] = {
	{0,0,5},{1,0,44},{2,0,10},{4,1,127},{5,0,52},{6,34,60},{9,1,127},{10,0,10},{11,0,3},{12,1,10},{-1,0,0}
};
static const SS_XGParamRange GATE_RANGES[] = {
	{0,0,1},{1,0,44},{2,0,10},{4,1,127},{5,0,52},{6,34,60},{9,1,127},{10,0,10},{11,0,3},{12,1,10},{-1,0,0}
};
static void er_update(SS_XGEffect *e) {
	EarlyReflection *t = (EarlyReflection *)e;
	const int16_t *p = e->parameters;
	const int patternIndex = t->patternOffset + p[0];
	const Pattern *pat = &PATTERNS[patternIndex];
	const int initial = ss_xg_initial_delay(p[3]);
	const int shift = SS_XG_LIVENESS_SHIFTS[p[10]];
	const int count = pat->pairs;
	const int last = initial + ss_xg_room_scaled(pat->data[2 * count - 2], p[1]);
	t->reflectionCount = count;
	ss_xg_tapped_line_set_read_count(&t->rc.line, 1 + count);
	memset(t->gains, 0, sizeof(t->gains));
	for(int k = 0; k < count; k++) {
		const int level = pat->data[2 * k + 1];
		ss_xg_tapped_line_set_tap(&t->rc.line, k + 1,
			initial + ss_xg_room_scaled(pat->data[2 * k], p[1]) + WET_LAG);
		t->gains[k] = (level < 0 ? -1 : 1) * ss_xg_reflection_gain(abs(level) + shift);
	}
	ss_xg_tapped_line_set_tap(&t->rc.line, 0, last);
	ss_xg_tapped_line_set_tap(&t->crossLeft, 0, SS_XG_CROSS_DELAYS[p[2]]);
	ss_xg_tapped_line_set_tap(&t->crossRight, 0, SS_XG_CROSS_DELAYS[p[2]]);
	t->feedback = ss_xg_feedback_gain(p[4]);
	ss_dsp_fo_lowpass(&t->rc.damping, ss_xg_high_damp_corner(p[12], e->sample_rate), 1);
	rc_update_common(&t->rc, p[5], p[6], ER_STAGES[patternIndex], p[11], p[2] == 0);
}
static void er_render(SS_XGEffect *e, const float *iL, const float *iR, float *oL, float *oR, int n) {
	EarlyReflection *t = (EarlyReflection *)e;
	ReflectionCommon *rc = &t->rc;
	for(int i = 0; i < n; i++) {
		const double x = rc_input(rc, iL[i], iR[i]);
		ss_xg_tapped_line_read(&rc->line);
		ss_xg_tapped_line_write(&rc->line, x + t->feedback * ss_dsp_fo_process(&rc->damping, rc->line.output[0]));
		double left = 0, right = 0;
		for(int k = 0; k < t->reflectionCount; k += 2) {
			left += t->gains[k] * rc->line.output[k + 1];
			right += t->gains[k + 1] * rc->line.output[k + 2];
		}
		ss_xg_tapped_line_read(&t->crossLeft);
		ss_xg_tapped_line_read(&t->crossRight);
		ss_xg_tapped_line_write(&t->crossLeft, left);
		ss_xg_tapped_line_write(&t->crossRight, right);
		oL[i] = (float)(iL[i] * e->dry + ss_xg_diffuser_process(&rc->outputStageLeft, left + t->crossRight.output[0]) * e->wet);
		oR[i] = (float)(iR[i] * e->dry + ss_xg_diffuser_process(&rc->outputStageRight, right + t->crossLeft.output[0]) * e->wet);
	}
}
static void er_clear(SS_XGEffect *e) {
	EarlyReflection *t = (EarlyReflection *)e;
	rc_clear(&t->rc);
	ss_xg_tapped_line_clear(&t->crossLeft);
	ss_xg_tapped_line_clear(&t->crossRight);
}
static void er_destroy(SS_XGEffect *e) {
	EarlyReflection *t = (EarlyReflection *)e;
	rc_free(&t->rc);
	ss_xg_tapped_line_free(&t->crossLeft);
	ss_xg_tapped_line_free(&t->crossRight);
	free(e);
}
static SS_XGEffect *er_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock block, uint32_t type,
                           const int16_t *defaults, const SS_XGParamRange *ranges, int patternOffset) {
	EarlyReflection *t = (EarlyReflection *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	ss_xg_effect_init(&t->base, sr, m, block);
	t->base.type = type;
	t->base.defaults = defaults;
	t->base.ranges = ranges;
	t->base.mix_law = SS_XG_MIX_BALANCE;
	t->base.update = er_update; t->base.render = er_render;
	t->base.clear = er_clear; t->base.destroy = er_destroy;
	const unsigned longestReflection = ss_xg_initial_delay(127) + ss_xg_room_scaled(4978, 44);
	rc_init(&t->rc, sr, m, REFLECTIONS + 1, longestReflection + WET_LAG, true);
	ss_xg_tapped_line_init(&t->crossLeft, sr, m, 1, LONGEST_CROSS, NULL, 0, CROSS_BAND);
	ss_xg_tapped_line_init(&t->crossRight, sr, m, 1, LONGEST_CROSS, NULL, 0, CROSS_BAND);
	t->patternOffset = patternOffset;
	t->reflectionCount = REFLECTIONS;
	t->feedback = 0;
	ss_xg_effect_reset(&t->base);
	return &t->base;
}
static const int16_t ER1_DEFAULTS[16] = { 0,19,5,16,64,0,46,0,0,32,5,0,10,0,0,0 };
static const int16_t ER2_DEFAULTS[16] = { 2,7,10,16,64,3,46,0,0,32,5,2,10,0,0,0 };
static const int16_t GATE_DEFAULTS[16] = { 0,15,6,2,64,0,44,0,0,32,4,3,10,0,0,0 };
static const int16_t RGATE_DEFAULTS[16] = { 1,19,8,3,64,0,47,0,0,32,6,3,10,0,0,0 };
SS_XGEffect *ss_xg_early_reflection1_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b) {
	return er_new(sr, m, b, 0x0900, ER1_DEFAULTS, ER_RANGES, 0);
}
SS_XGEffect *ss_xg_early_reflection2_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b) {
	return er_new(sr, m, b, 0x0901, ER2_DEFAULTS, ER_RANGES, 0);
}
SS_XGEffect *ss_xg_gate_reverb_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b) {
	return er_new(sr, m, b, 0x0A00, GATE_DEFAULTS, GATE_RANGES, 6);
}
SS_XGEffect *ss_xg_reverse_gate_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b) {
	return er_new(sr, m, b, 0x0B00, RGATE_DEFAULTS, GATE_RANGES, 8);
}

/* ── KARAOKE 1-3 ─────────────────────────────────────────────────────────── */

typedef struct { SS_XGEffect base; ReflectionCommon rc; } Karaoke;

static const SS_XGParamRange KARAOKE_RANGES[] = { {1,1,127},{2,0,52},{3,34,60},{9,1,127},{-1,0,0} };
static const SS_XGParamRange KARAOKE1_RANGES[] = { {1,1,127},{2,0,52},{3,34,60},{9,1,127},{10,2,2},{-1,0,0} };
static const SS_XGParamRange KARAOKE2_RANGES[] = { {1,1,127},{2,0,52},{3,34,60},{9,1,127},{10,1,1},{-1,0,0} };
static const SS_XGParamRange KARAOKE3_RANGES[] = { {1,1,127},{2,0,52},{3,34,60},{9,1,127},{10,0,0},{-1,0,0} };

static void karaoke_update(SS_XGEffect *e) {
	Karaoke *t = (Karaoke *)e;
	const int16_t *p = e->parameters;
	const int delay = ss_xg_karaoke_delay(p[0]);
	ss_xg_tapped_line_set_tap(&t->rc.line, 0, delay);
	ss_xg_tapped_line_set_tap(&t->rc.line, 1, delay + WET_LAG);
	/* The damping low pass carries the feedback gain as its DC gain. */
	ss_dsp_fo_lowpass(&t->rc.damping,
		ss_dsp_prototype_corner(11025, e->sample_rate, SS_XG_GRID_RATE), ss_xg_feedback_gain(p[1]));
	rc_update_common(&t->rc, p[2], p[3], STAGES_KARAOKE, p[10], false);
}
static void karaoke_render(SS_XGEffect *e, const float *iL, const float *iR, float *oL, float *oR, int n) {
	Karaoke *t = (Karaoke *)e;
	ReflectionCommon *rc = &t->rc;
	for(int i = 0; i < n; i++) {
		const double x = rc_input(rc, iL[i], iR[i]);
		ss_xg_tapped_line_read(&rc->line);
		ss_xg_tapped_line_write(&rc->line, x + ss_dsp_fo_process(&rc->damping, rc->line.output[0]));
		const double half = 0.5 * rc->line.output[1];
		oL[i] = (float)(iL[i] * e->dry + ss_xg_diffuser_process(&rc->outputStageLeft, half) * e->wet);
		oR[i] = (float)(iR[i] * e->dry + ss_xg_diffuser_process(&rc->outputStageRight, half) * e->wet);
	}
}
static void karaoke_clear(SS_XGEffect *e) { rc_clear(&((Karaoke *)e)->rc); }
static void karaoke_destroy(SS_XGEffect *e) { rc_free(&((Karaoke *)e)->rc); free(e); }
static SS_XGEffect *karaoke_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock block, uint32_t type,
                                const int16_t *defaults, const SS_XGParamRange *ranges) {
	Karaoke *t = (Karaoke *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	ss_xg_effect_init(&t->base, sr, m, block);
	t->base.type = type;
	t->base.defaults = defaults;
	t->base.ranges = ranges;
	t->base.mix_law = SS_XG_MIX_BALANCE;
	t->base.update = karaoke_update; t->base.render = karaoke_render;
	t->base.clear = karaoke_clear; t->base.destroy = karaoke_destroy;
	rc_init(&t->rc, sr, m, 2, ss_xg_karaoke_delay(127) + WET_LAG, false);
	ss_xg_effect_reset(&t->base);
	return &t->base;
}
static const int16_t K1_DEFAULTS[16] = { 63,97,0,48,0,0,0,0,0,64,2,0,0,0,0,0 };
static const int16_t K2_DEFAULTS[16] = { 55,105,0,50,0,0,0,0,0,64,1,0,0,0,0,0 };
static const int16_t K3_DEFAULTS[16] = { 43,110,14,53,0,0,0,0,0,64,0,0,0,0,0,0 };
SS_XGEffect *ss_xg_karaoke1_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b) {
	return karaoke_new(sr, m, b, 0x1400, K1_DEFAULTS, KARAOKE1_RANGES);
}
SS_XGEffect *ss_xg_karaoke2_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b) {
	return karaoke_new(sr, m, b, 0x1401, K2_DEFAULTS, KARAOKE2_RANGES);
}
SS_XGEffect *ss_xg_karaoke3_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b) {
	return karaoke_new(sr, m, b, 0x1402, K3_DEFAULTS, KARAOKE3_RANGES);
}
