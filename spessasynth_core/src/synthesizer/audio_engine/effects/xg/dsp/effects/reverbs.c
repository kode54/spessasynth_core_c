/*
 * reverbs.c
 * Port of upstream effects/xg/implementation/dsp/effects/reverbs.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "reverbs.h"
#include "../blocks/tapped_line.h"
#include "../blocks/diffuser.h"
#include "../conversion.h"
#include "../levels.h"
#include "../../../dsp/first_order_filter.h"

#define REVERB_BLOCK_LINES 6
#define VARIATION_LINES 4
#define VARIATION_PRE_DELAY_GAIN 1.1875
#define FIRST_OUTPUT_STAGE_GAIN 2
#define LINE_INPUT 0.2041

typedef struct { double delay, gain; } RStage;
typedef struct {
	int lines[6], taps[6];
	RStage input[2], left[2], right[2];
	bool has_deep; int deep_line, deep_delay;
} ReverbFamily;
typedef struct { int taps[4]; double left[4], right[4]; } ReverbEarly;
typedef struct { bool has; double freq, gain; } Tone;
typedef struct { bool has; int wall; SS_XGRoomDecay decays[3]; } Room;

static const ReverbFamily HALL = {
	{4570,3920,3295,2894,2254,4103}, {3643,2988,2369,1388,919,2167},
	{{1255,0.658},{976,0.7}}, {{829,0.711},{680,0.709}}, {{842,0.707},{694,0.704}}, false,0,0
};
static const ReverbFamily ROOM = {
	{2645,2233,1909,1657,1440,2970}, {2337,1939,1644,1053,1175,2607},
	{{485,0.608},{603,0.56}}, {{212,0.622},{327,0.627}}, {{224,0.604},{321,0.632}}, false,0,0
};
static const ReverbFamily STAGE = {
	{3608,3392,3221,2884,2430,3934}, {3216,2533,1994,1391,718,3492},
	{{1466,0.691},{1257,0.712}}, {{825,0.676},{1063,0.621}}, {{847,0.669},{1071,0.619}}, false,0,0
};
static const ReverbFamily PLATE = {
	{2080,1656,1206,1080,0,1909}, {1155,919,695,591,0,1103},
	{{753,0.57},{589,0.581}}, {{253,0.567},{380,0.633}}, {{249,0.632},{385,0.628}}, true,3,2895
};

static const ReverbEarly HALL_EARLY = { {677,1223,1921,2711}, {0.15,0.1335,0.1275,0.093}, {0.15,0.1335,0.1275,0.093} };
static const ReverbEarly ROOM_EARLY = { {661,1223,1466,1921}, {0.135,0.12,0.0675,0.117}, {0.135,0.12,0.0675,0.117} };
static const ReverbEarly STAGE_EARLY = { {617,749,0,0}, {0.096,0.078,0,0}, {0.096,0,0.084,0} };
static const ReverbEarly PLATE_EARLY = { {50,154,160,199}, {0.12,0.147,0,0.096}, {0.12,0.147,0.096,0} };
static const ReverbEarly WHITE_ROOM_EARLY = { {771,1036,1609,1874}, {0.0954,0,0.1125,0}, {0.0954,0.105,0,0.1275} };
static const ReverbEarly CANYON_EARLY = { {2403,2579,3373,3770}, {0.0318,0.0145,0.0352,0.0144}, {0.0318,0.0312,0.0129,0.0394} };
static const ReverbEarly BASEMENT_EARLY = { {1433,1609,2403,2778}, {0.0477,0.0136,0.055,0.0112}, {0.0477,0.0507,0.0147,0.0634} };

static const Tone NO_TONE = { false, 0, 0 };
static const Tone LOW_BOOST_100 = { true, 100, 2 };
static const Tone LOW_BOOST_200 = { true, 200, 2 };
static const Tone LOW_BOOST_250 = { true, 250, 12 };
static const Tone LOW_CUT_1K = { true, 1000, -2 };
static const Room NO_ROOM = { false, 0, {0,0,0} };
static const Room WHITE_ROOM = { true, 1, {SS_XG_ROOM_EVEN,SS_XG_ROOM_EVEN,SS_XG_ROOM_LONGER} };
static const Room TUNNEL_ROOM = { true, 2, {SS_XG_ROOM_EVEN,SS_XG_ROOM_EVEN,SS_XG_ROOM_EVEN} };
static const Room CANYON_ROOM = { true, 0, {SS_XG_ROOM_LONGER,SS_XG_ROOM_EVEN,SS_XG_ROOM_EVEN} };
static const Room BASEMENT_ROOM = { true, 1, {SS_XG_ROOM_SHORTER,SS_XG_ROOM_EVEN,SS_XG_ROOM_LONGER} };

static const SS_XGParamRange REVERB_RANGES[] = {
	{0,0,69},{1,0,10},{2,0,63},{3,0,52},{4,34,60},{5,0,37},{6,0,73},{7,0,104},{8,0,30},
	{9,1,127},{10,0,63},{11,0,4},{12,1,127},{13,1,10},{14,1,127},{-1,0,0}
};
static const bool PRE3_BAND[3] = { true, false, false };
static const bool PRE5_BAND[5] = { true, false, false, false, false };

typedef struct {
	SS_XGEffect base;
	const ReverbFamily *family;
	const ReverbEarly *early;
	Tone tone; Room room;
	bool mono, pre_shared;
	SS_DSPFirstOrder highPassLeft, highPassRight, lowPassLeft, lowPassRight, toneFilter;
	SS_XGTappedLine preLeft, preRight;
	SS_XGTappedLine *preR;
	SS_XGDiffuser inputStages[2], leftStages[2], rightStages[2];
	SS_XGTappedLine lines[REVERB_BLOCK_LINES];
	int familyLines[REVERB_BLOCK_LINES], line_count;
	SS_XGTappedLine *deepLine;
	SS_DSPFirstOrder damping[REVERB_BLOCK_LINES];
	double inputGains[REVERB_BLOCK_LINES];
	double earlyLeft[4], earlyRight[4];
	double feedback, reverbLevel;
} Reverb;

static int room_dimension(const Reverb *t, int line) {
	if(!t->mono) return line / 2;
	return line == 3 ? t->room.wall : line;
}

static void reverb_update(SS_XGEffect *e) {
	Reverb *t = (Reverb *)e;
	const int16_t *p = e->parameters;
	const ReverbFamily *fam = t->family;
	const ReverbEarly *early = t->early;
	ss_dsp_fo_highpass(&t->highPassLeft, ss_xg_eq_frequency(p[3]), 1);
	ss_dsp_fo_highpass(&t->highPassRight, ss_xg_eq_frequency(p[3]), 1);
	ss_dsp_fo_lowpass(&t->lowPassLeft, ss_xg_eq_frequency(p[4]), 1);
	ss_dsp_fo_lowpass(&t->lowPassRight, ss_xg_eq_frequency(p[4]), 1);
	if(t->tone.has) ss_dsp_fo_low_shelf_plateau(&t->toneFilter, t->tone.freq, t->tone.gain);
	else ss_dsp_fo_off(&t->toneFilter);
	const int spread = SS_XG_DIFFUSION_SPREAD[p[1]];
	const int initial = ss_xg_initial_delay(p[2]);
	const int pre = initial + ss_xg_initial_delay(p[10]);
	t->feedback = ss_xg_feedback_gain(p[14]);
	const double earlyLevel = ss_xg_balance_dry(p[12]);
	t->reverbLevel = ss_xg_balance_wet(p[12]);
	ss_xg_tapped_line_set_tap(&t->preLeft, 0, pre);
	if(t->mono) {
		ss_xg_tapped_line_set_tap(&t->preLeft, 1, initial);
		ss_xg_tapped_line_set_tap(&t->preLeft, 2, initial + spread);
		const double single = 2 * early->left[0] * earlyLevel;
		t->earlyLeft[0] = single; t->earlyRight[0] = single;
	} else {
		ss_xg_tapped_line_set_tap(&t->preRight, 0, pre);
		for(int tt = 0; tt < 4; tt++) {
			const bool odd = (tt & 1) == 1;
			ss_xg_tapped_line_set_tap(&t->preLeft, tt + 1, initial + early->taps[tt] + (odd ? spread : 0));
			ss_xg_tapped_line_set_tap(&t->preRight, tt + 1, initial + early->taps[tt] + (odd ? 0 : spread));
			t->earlyLeft[tt] = early->left[tt] * earlyLevel;
			t->earlyRight[tt] = early->right[tt] * earlyLevel;
		}
	}
	const int density = p[11];
	for(int i = 0; i < 2; i++) {
		ss_xg_diffuser_set(&t->inputStages[i], fam->input[i].delay, fam->input[i].gain, density >= 4 - i);
		ss_xg_diffuser_set(&t->leftStages[i], fam->left[i].delay, fam->left[i].gain, density >= 2 - i);
		ss_xg_diffuser_set(&t->rightStages[i], spread == 0 ? fam->left[i].delay : fam->right[i].delay,
		                   fam->right[i].gain, density >= 2 - i);
	}
	const double damp = ss_xg_high_damp_corner(p[13], e->sample_rate);
	for(int i = 0; i < t->line_count; i++) {
		const int k = t->familyLines[i];
		int length, tap; double time;
		if(t->room.has) {
			const int dimension = room_dimension(t, k);
			const bool wall = t->mono ? k == 3 : (k & 1) == 1;
			const int size = p[5 + dimension] + (wall ? p[8] : 0);
			length = ss_xg_room_line(size);
			tap = ss_xg_room_tap(size);
			time = ss_xg_room_reverb_time(p[0], t->room.decays[dimension]);
		} else {
			length = fam->lines[k];
			tap = fam->taps[k];
			time = ss_xg_reverb_time(p[0]);
		}
		const double gain = pow(10.0, (-3 * (length / SS_XG_GRID_RATE)) / time);
		t->inputGains[i] = LINE_INPUT * sqrt(fmax(0, 1 - gain * gain));
		ss_dsp_fo_lowpass(&t->damping[i], damp, gain);
		SS_XGTappedLine *line = &t->lines[i];
		ss_xg_tapped_line_set_tap(line, 0, length);
		const bool odd = (k & 1) == 1;
		ss_xg_tapped_line_set_tap(line, 1, odd ? tap - spread : tap);
		ss_xg_tapped_line_set_tap(line, 2, odd ? tap : tap - spread);
		if(line == t->deepLine) ss_xg_tapped_line_set_tap(line, 3, fam->deep_delay);
	}
}

static void reverb_render_stereo(Reverb *t, const float *iL, const float *iR, float *oL, float *oR, int n) {
	const double level = t->reverbLevel;
	for(int i = 0; i < n; i++) {
		const double l = ss_dsp_fo_process(&t->lowPassLeft, ss_dsp_fo_process(&t->highPassLeft, iL[i]));
		const double r = ss_dsp_fo_process(&t->lowPassRight, ss_dsp_fo_process(&t->highPassRight, iR[i]));
		ss_xg_tapped_line_read(&t->preLeft);
		ss_xg_tapped_line_read(&t->preRight);
		ss_xg_tapped_line_write(&t->preLeft, l + t->feedback * t->preLeft.output[0]);
		ss_xg_tapped_line_write(&t->preRight, r + t->feedback * t->preRight.output[0]);
		const double diffused = ss_xg_diffuser_process(&t->inputStages[1],
			ss_xg_diffuser_process(&t->inputStages[0],
				ss_dsp_fo_process(&t->toneFilter, 0.5 * (t->preLeft.output[0] + t->preRight.output[0]))));
		double sumLeft = 0, sumRight = 0;
		for(int k = 0; k < t->line_count; k++) {
			SS_XGTappedLine *line = &t->lines[k];
			ss_xg_tapped_line_read(line);
			ss_xg_tapped_line_write(line, t->inputGains[k] * diffused + ss_dsp_fo_process(&t->damping[k], line->output[0]));
			sumLeft += line->output[1];
			sumRight += line->output[2];
		}
		if(t->deepLine) sumLeft += t->deepLine->output[3];
		const double wetLeft = t->earlyLeft[0]*t->preLeft.output[1] + t->earlyLeft[1]*t->preLeft.output[2] +
			t->earlyLeft[2]*t->preLeft.output[3] + t->earlyLeft[3]*t->preLeft.output[4] + level*sumLeft;
		const double wetRight = t->earlyRight[0]*t->preRight.output[1] + t->earlyRight[1]*t->preRight.output[2] +
			t->earlyRight[2]*t->preRight.output[3] + t->earlyRight[3]*t->preRight.output[4] + level*sumRight;
		oL[i] = (float)ss_xg_diffuser_process(&t->leftStages[1], FIRST_OUTPUT_STAGE_GAIN * ss_xg_diffuser_process(&t->leftStages[0], wetLeft));
		oR[i] = (float)ss_xg_diffuser_process(&t->rightStages[1], FIRST_OUTPUT_STAGE_GAIN * ss_xg_diffuser_process(&t->rightStages[0], wetRight));
	}
}
static void reverb_render_mono(Reverb *t, const float *iL, const float *iR, float *oL, float *oR, int n) {
	const double level = t->reverbLevel;
	const double earlyLeft = t->earlyLeft[0], earlyRight = t->earlyRight[0];
	for(int i = 0; i < n; i++) {
		const double input = ss_dsp_fo_process(&t->lowPassLeft,
			ss_dsp_fo_process(&t->highPassLeft, 0.5 * (iL[i] + iR[i])));
		ss_xg_tapped_line_read(&t->preLeft);
		ss_xg_tapped_line_write(&t->preLeft, input + t->feedback * t->preLeft.output[0]);
		const double diffused = ss_xg_diffuser_process(&t->inputStages[1],
			ss_xg_diffuser_process(&t->inputStages[0],
				ss_dsp_fo_process(&t->toneFilter, VARIATION_PRE_DELAY_GAIN * t->preLeft.output[0])));
		double sumLeft = 0, sumRight = 0;
		for(int k = 0; k < t->line_count; k++) {
			SS_XGTappedLine *line = &t->lines[k];
			ss_xg_tapped_line_read(line);
			ss_xg_tapped_line_write(line, t->inputGains[k] * diffused + ss_dsp_fo_process(&t->damping[k], line->output[0]));
			sumLeft += line->output[1];
			sumRight += line->output[2];
		}
		const double wetLeft = ss_xg_diffuser_process(&t->leftStages[1],
			FIRST_OUTPUT_STAGE_GAIN * ss_xg_diffuser_process(&t->leftStages[0], earlyLeft * t->preLeft.output[1] + level * sumLeft));
		const double wetRight = ss_xg_diffuser_process(&t->rightStages[1],
			FIRST_OUTPUT_STAGE_GAIN * ss_xg_diffuser_process(&t->rightStages[0], earlyRight * t->preLeft.output[2] + level * sumRight));
		oL[i] = (float)(iL[i] * t->base.dry + wetLeft * t->base.wet);
		oR[i] = (float)(iR[i] * t->base.dry + wetRight * t->base.wet);
	}
}
static void reverb_render(SS_XGEffect *e, const float *iL, const float *iR, float *oL, float *oR, int n) {
	Reverb *t = (Reverb *)e;
	if(t->mono) reverb_render_mono(t, iL, iR, oL, oR, n);
	else reverb_render_stereo(t, iL, iR, oL, oR, n);
}
static void reverb_clear(SS_XGEffect *e) {
	Reverb *t = (Reverb *)e;
	ss_dsp_fo_clear(&t->highPassLeft); ss_dsp_fo_clear(&t->highPassRight);
	ss_dsp_fo_clear(&t->lowPassLeft); ss_dsp_fo_clear(&t->lowPassRight);
	ss_dsp_fo_clear(&t->toneFilter);
	ss_xg_tapped_line_clear(&t->preLeft);
	if(!t->pre_shared) ss_xg_tapped_line_clear(&t->preRight);
	for(int i = 0; i < 2; i++) {
		ss_xg_diffuser_clear(&t->inputStages[i]);
		ss_xg_diffuser_clear(&t->leftStages[i]);
		ss_xg_diffuser_clear(&t->rightStages[i]);
	}
	for(int i = 0; i < t->line_count; i++) {
		ss_xg_tapped_line_clear(&t->lines[i]);
		ss_dsp_fo_clear(&t->damping[i]);
	}
}
static void reverb_destroy(SS_XGEffect *e) {
	Reverb *t = (Reverb *)e;
	ss_xg_tapped_line_free(&t->preLeft);
	if(!t->pre_shared) ss_xg_tapped_line_free(&t->preRight);
	for(int i = 0; i < t->line_count; i++) ss_xg_tapped_line_free(&t->lines[i]);
	free(e);
}

static SS_XGEffect *reverb_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock block, uint32_t type,
                               const int16_t *defaults, const ReverbFamily *family, const ReverbEarly *early,
                               Tone tone, Room room) {
	Reverb *t = (Reverb *)calloc(1, sizeof(*t));
	if(!t) return NULL;
	ss_xg_effect_init(&t->base, sr, m, block);
	t->base.type = type;
	t->base.defaults = defaults;
	t->base.ranges = REVERB_RANGES;
	t->base.mix_law = SS_XG_MIX_BALANCE;
	t->base.update = reverb_update; t->base.render = reverb_render;
	t->base.clear = reverb_clear; t->base.destroy = reverb_destroy;
	t->family = family; t->early = early; t->tone = tone; t->room = room;
	t->mono = t->base.variation;
	ss_dsp_fo_init(&t->highPassLeft, sr); ss_dsp_fo_init(&t->highPassRight, sr);
	ss_dsp_fo_init(&t->lowPassLeft, sr); ss_dsp_fo_init(&t->lowPassRight, sr);
	ss_dsp_fo_init(&t->toneFilter, sr);
	const int longestDelay = ss_xg_initial_delay(63);
	int maxEarly = 0;
	for(int i = 0; i < 4; i++) if(early->taps[i] > maxEarly) maxEarly = early->taps[i];
	const unsigned longestEarly = longestDelay + maxEarly + SS_XG_DIFFUSION_SPREAD[10];
	const unsigned longestPre = (unsigned)fmax(2 * longestDelay, (int)longestEarly);
	if(t->mono) {
		ss_xg_tapped_line_init(&t->preLeft, sr, m, 3, longestPre, NULL, 0, PRE3_BAND);
		t->preR = &t->preLeft; t->pre_shared = true;
	} else {
		ss_xg_tapped_line_init(&t->preLeft, sr, m, 5, longestPre, NULL, 0, PRE5_BAND);
		ss_xg_tapped_line_init(&t->preRight, sr, m, 5, longestPre, NULL, 0, PRE5_BAND);
		t->preR = &t->preRight; t->pre_shared = false;
	}
	for(int i = 0; i < 2; i++) {
		ss_xg_diffuser_init(&t->inputStages[i], sr, m, (unsigned)family->input[i].delay, false);
		ss_xg_diffuser_init(&t->leftStages[i], sr, m, (unsigned)family->left[i].delay, false);
		const unsigned rd = (unsigned)fmax(family->right[i].delay, family->left[i].delay);
		ss_xg_diffuser_init(&t->rightStages[i], sr, m, rd, false);
	}
	const unsigned longestRoomLine = ss_xg_room_line(134);
	t->line_count = 0;
	t->deepLine = NULL;
	const int nlines = t->mono ? VARIATION_LINES : REVERB_BLOCK_LINES;
	for(int k = 0; k < nlines; k++) {
		if(room.has || family->lines[k] > 0) t->familyLines[t->line_count++] = k;
	}
	const bool has_deep = !t->mono && family->has_deep;
	for(int i = 0; i < t->line_count; i++) {
		const int k = t->familyLines[i];
		if(has_deep && family->deep_line == k) {
			ss_xg_tapped_line_init(&t->lines[i], sr, m, 4, family->deep_delay, NULL, 0, NULL);
			t->deepLine = &t->lines[i];
		} else {
			const unsigned len = room.has ? longestRoomLine : (unsigned)family->lines[k];
			ss_xg_tapped_line_init(&t->lines[i], sr, m, 3, len, NULL, 0, NULL);
		}
		ss_dsp_fo_init(&t->damping[i], sr);
	}
	t->feedback = 0; t->reverbLevel = 1;
	ss_xg_effect_reset(&t->base);
	return &t->base;
}

#define RV(name, type, fam, early, tone, room, ...) \
	static const int16_t name##_DEFAULTS[16] = { __VA_ARGS__ }; \
	SS_XGEffect *ss_xg_##name##_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b) { \
		return reverb_new(sr, m, b, type, name##_DEFAULTS, fam, early, tone, room); \
	}

RV(hall1, 0x0100, &HALL, &HALL_EARLY, NO_TONE, NO_ROOM, 18,10,8,13,49,0,0,0,0,40,0,4,50,8,64,0)
RV(hall2, 0x0101, &HALL, &HALL_EARLY, LOW_BOOST_100, NO_ROOM, 25,10,28,6,46,0,0,0,0,40,13,3,74,7,64,0)
RV(hallm, 0x0106, &HALL, &HALL_EARLY, NO_TONE, NO_ROOM, 18,10,8,13,49,0,0,0,0,40,0,4,50,8,64,0)
RV(halll, 0x0107, &HALL, &HALL_EARLY, LOW_BOOST_100, NO_ROOM, 18,10,28,6,46,0,0,0,0,40,13,3,74,7,64,0)
RV(room1, 0x0200, &ROOM, &ROOM_EARLY, LOW_BOOST_100, NO_ROOM, 5,10,16,4,49,0,0,0,0,40,5,3,64,8,64,0)
RV(room2, 0x0201, &ROOM, &ROOM_EARLY, LOW_BOOST_200, NO_ROOM, 12,10,5,4,38,0,0,0,0,40,0,4,50,8,64,0)
RV(room3, 0x0202, &ROOM, &ROOM_EARLY, NO_TONE, NO_ROOM, 9,10,47,5,36,0,0,0,0,40,0,4,60,8,64,0)
RV(rooms, 0x0205, &ROOM, &ROOM_EARLY, LOW_BOOST_200, NO_ROOM, 11,10,5,4,38,0,0,0,0,40,0,4,50,8,64,0)
RV(roomm, 0x0206, &ROOM, &ROOM_EARLY, LOW_BOOST_100, NO_ROOM, 13,10,16,4,49,0,0,0,0,40,5,3,64,8,64,0)
RV(rooml, 0x0207, &ROOM, &ROOM_EARLY, NO_TONE, NO_ROOM, 15,10,47,5,36,0,0,0,0,40,0,4,60,8,64,0)
RV(stage1, 0x0300, &STAGE, &STAGE_EARLY, NO_TONE, NO_ROOM, 19,10,16,7,54,0,0,0,0,40,0,3,64,6,64,0)
RV(stage2, 0x0301, &STAGE, &STAGE_EARLY, LOW_CUT_1K, NO_ROOM, 11,10,16,7,51,0,0,0,0,40,2,2,64,6,64,0)
RV(plate, 0x0400, &PLATE, &PLATE_EARLY, NO_TONE, NO_ROOM, 25,10,6,8,49,0,0,0,0,40,2,3,64,5,64,0)
RV(gm_plate, 0x0407, &PLATE, &PLATE_EARLY, NO_TONE, NO_ROOM, 13,10,6,8,49,0,0,0,0,40,2,3,64,5,64,0)
RV(white_room, 0x1000, &ROOM, &WHITE_ROOM_EARLY, NO_TONE, WHITE_ROOM, 9,5,11,0,46,30,50,70,7,40,34,4,64,7,64,0)
RV(tunnel, 0x1100, &ROOM, &WHITE_ROOM_EARLY, NO_TONE, TUNNEL_ROOM, 48,6,19,0,44,33,52,70,16,40,20,4,64,7,64,0)
RV(canyon, 0x1200, &ROOM, &CANYON_EARLY, LOW_BOOST_250, CANYON_ROOM, 59,6,63,0,45,34,62,91,13,40,25,4,64,4,64,0)
RV(basement, 0x1300, &ROOM, &BASEMENT_EARLY, NO_TONE, BASEMENT_ROOM, 3,6,3,0,34,26,29,59,15,40,32,4,64,8,64,0)
