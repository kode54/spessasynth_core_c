/*
 * conversion.c
 * Port of upstream effects/xg/implementation/dsp/conversion.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>

#include "conversion.h"
#include "../../dsp/first_order_filter.h"

#define TENTH_MS_COUNT 18063
#define DECAY_STEP 24.707
#define ROOM_TIME_SCALE 0.973
#define REFLECTION_DROP 3.1622
#define DRIVE_FLOOR (704.0 / 32767)
#define COMPENSATED_DRIVE 10
#define SWEEP_FLOOR (1.0 / 16384) /* 2^-14 */

/* ── EQ ──────────────────────────────────────────────────────────────────── */

static const double EQ_FREQUENCIES[61] = {
	20, 22, 25, 28, 32, 36, 40, 45, 50, 56, 63, 70, 80, 90, 100, 110, 125, 140,
	160, 180, 200, 225, 250, 280, 315, 355, 400, 450, 500, 560, 630, 700, 800,
	900, 1000, 1100, 1200, 1400, 1600, 1800, 2000, 2200, 2500, 2800, 3200, 3600,
	4000, 4500, 5000, 5600, 6300, 7000, 8000, 9000, 10000, 11000, 12000,
	14000, 16000, 18000, 20000
};
double ss_xg_eq_frequency(int index) {
	int i = index < 0 ? 0 : (index > 60 ? 60 : index);
	return EQ_FREQUENCIES[i];
}
double ss_xg_eq_gain(int value) {
	int g = value - 64;
	return g < -12 ? -12 : (g > 12 ? 12 : g);
}
double ss_xg_eq_q(int width) { return width / 10.0; }

/* ── Delays ──────────────────────────────────────────────────────────────── */

int ss_xg_delay_samples(int value) { return (value * TENTH_MS_COUNT) / 4096; }
double ss_xg_feedback_gain(int value) { return ((value - 64) * 125) / 8192.0; }
double ss_xg_high_damp_weight(int value) { return (value + 8) / 18.0; }
double ss_xg_level_gain(int value) { return pow(value / 127.0, 2); }

/* ── LFO and modulation ──────────────────────────────────────────────────── */

static const int LFO_POINTS[8][2] = {
	{0, 0}, {64, 64}, {76, 88}, {88, 136}, {101, 240}, {113, 432}, {125, 816}, {127, 944}
};
#define LFO_UNIT (22050.0 / 524288)
double ss_xg_lfo_frequency(int value) {
	const int v = value < 0 ? 0 : (value > 127 ? 127 : value);
	for(int i = 1; i < 8; i++) {
		const int high = LFO_POINTS[i][0], top = LFO_POINTS[i][1];
		if(v <= high) {
			const int low = LFO_POINTS[i - 1][0], bottom = LFO_POINTS[i - 1][1];
			return (bottom + ((top - bottom) * (v - low)) / (double)(high - low)) * LFO_UNIT;
		}
	}
	return LFO_POINTS[7][1] * LFO_UNIT;
}
static const int COARSE_OFFSET[27] = {
	111, 122, 133, 144, 155, 171, 186, 202, 218, 233, 249, 265, 280, 296, 312,
	328, 343, 359, 375, 390, 406, 422, 437, 453, 469, 484, 500
};
int ss_xg_offset_samples(int value) {
	const int v = value < 0 ? 0 : (value > 127 ? 127 : value);
	return ss_xg_delay_samples(v <= 100 ? v : COARSE_OFFSET[v - 101]);
}
int ss_xg_chorus_sweep(int value) { return (1024 * value) / 127; }
int ss_xg_flanger_sweep(int value) { return (512 * value) / 127; }
double ss_xg_chorus_feedback(int value) { return ((value - 64) * 94) / 8192.0; }
int ss_xg_pitch_sweep(int value) { return 4 * (value >> 2); }
int ss_xg_symphonic_slow_sweep(int value) { return (((5 * value) >> 3) * 512) / 127; }
int ss_xg_symphonic_fast_sweep(int value) { return (((3 * value) >> 3) * 512) / 127; }
double ss_xg_phase_lead(int value) { return ((value - 64) * 3) / 180.0; }
double ss_xg_phaser_sweep(double position) {
	const double r = position / 127;
	const double x = r * r;
	return SWEEP_FLOOR + (1 - SWEEP_FLOOR) * x * x;
}
static const unsigned short WAH_CUTOFFS[128] = {
	244, 256, 269, 282, 297, 312, 329, 346, 365, 385, 406, 429, 453, 478, 504, 533, 562, 593, 626, 661, 698, 736,
	776, 818, 862, 908, 957, 1007, 1060, 1115, 1173, 1233, 1296, 1361, 1429, 1500, 1573, 1650, 1729, 1811, 1897,
	1986, 2079, 2174, 2273, 2376, 2482, 2592, 2706, 2824, 2945, 3071, 3201, 3336, 3474, 3617, 3765, 3917, 4074, 4235,
	4402, 4574, 4751, 4933, 5121, 5312, 5511, 5715, 5925, 6141, 6361, 6589, 6823, 7063, 7310, 7561, 7821, 8088, 8361,
	8642, 8929, 9222, 9524, 9833, 10150, 10475, 10806, 11146, 11494, 11851, 12217, 12588, 12970, 13360,
	13761, 14169, 14587, 15011, 15447, 15893, 16349, 16814, 17287, 17772, 18267, 18773, 19290, 19814,
	20352, 20900, 21460, 22031, 22613, 23204, 23810, 24426, 25057, 25698, 26348, 27014, 27693, 28385,
	29089, 29803, 30534, 31278, 32036, 32767
};
double ss_xg_wah_cutoff(double value) {
	const double v = value < 0 ? 0 : (value > 127 ? 127 : value);
	const int i = (int)floor(v) < 126 ? (int)floor(v) : 126;
	return (WAH_CUTOFFS[i] + (WAH_CUTOFFS[i + 1] - WAH_CUTOFFS[i]) * (v - i)) / 32768.0;
}

/* ── Space ───────────────────────────────────────────────────────────────── */

int ss_xg_initial_delay(int value) { return ss_xg_delay_samples((int)lround(1 + (value * 1999.0) / 127)); }
int ss_xg_karaoke_delay(int value) { return ss_xg_delay_samples((int)lround(1 + (value * 3999.0) / 127)); }
static const double HIGH_DAMP_FREQUENCIES[10] = {
	4000, 5000, 6300, 7000, 8000, 9000, 10000, 11000, 16000, 20000
};
double ss_xg_high_damp_corner(int value, double sampleRate) {
	int v = value < 1 ? 1 : (value > 10 ? 10 : value);
	return ss_dsp_prototype_corner(HIGH_DAMP_FREQUENCIES[v - 1], sampleRate, SS_XG_GRID_RATE);
}
static const double REVERB_TIMES[70] = {
	0.099, 0.103, 0.205, 0.307, 0.407, 0.498, 0.61, 0.689, 0.81, 0.915, 0.992,
	1.12, 1.214, 1.317, 1.427, 1.486, 1.612, 1.678, 1.82, 1.895, 1.973, 2.14,
	2.228, 2.32, 2.416, 2.515, 2.619, 2.728, 2.84, 2.957, 2.957, 3.08, 3.207,
	3.339, 3.477, 3.477, 3.621, 3.771, 3.771, 3.926, 4.088, 4.088, 4.257, 4.257,
	4.432, 4.432, 4.616, 4.807, 4.807, 5.004, 5.004, 5.426, 6.126, 6.642, 6.917,
	7.499, 8.13, 8.463, 9.181, 9.557, 9.951, 11.236, 12.182, 13.204, 14.315,
	14.911, 16.163, 16.826, 18.247, 18.996
};
double ss_xg_reverb_time(int value) {
	int v = value < 0 ? 0 : (value > 69 ? 69 : value);
	return REVERB_TIMES[v];
}
static const int LONGER_DECAY_STEPS[70] = {
	1, 17, 10, 7, 5, 8, 7, 7, 5, 5, 7, 6, 5, 5, 4, 6, 5, 6, 5, 5, 6, 5, 5, 5, 5,
	5, 5, 5, 5, 4, 6, 5, 5, 5, 4, 5, 5, 4, 5, 5, 4, 4, 3, 3, 2, 3, 2, 1, 1, 2,
	7, 6, 5, 5, 5, 5, 3, 3, 2, 4, 7, 6, 5, 5, 4, 3, 3, 2, 1, 0
};
static const int SHORTER_DECAY_STEPS[70] = {
	0, -1, -17, -10, -7, -12, -10, -8, -7, -7, -9, -8, -7, -7, -6, -7, -7, -6,
	-6, -6, -7, -7, -7, -6, -6, -7, -7, -6, -6, -6, -6, -6, -6, -6, -6, -6, -6,
	-6, -6, -6, -7, -6, -6, -5, -6, -6, -6, -6, -4, -3, -1, -3, -5, -7, -6, -8,
	-7, -6, -5, -4, -4, -5, -6, -7, -6, -7, -7, -6, -2, -1
};
double ss_xg_room_reverb_time(int value, SS_XGRoomDecay decay) {
	const int v = value < 0 ? 0 : (value > 69 ? 69 : value);
	const int steps = decay == SS_XG_ROOM_LONGER ? LONGER_DECAY_STEPS[v]
		: decay == SS_XG_ROOM_SHORTER ? SHORTER_DECAY_STEPS[v] : 0;
	return REVERB_TIMES[v] * ROOM_TIME_SCALE * exp(steps / DECAY_STEP);
}
const int SS_XG_DIFFUSION_SPREAD[11] = { 0, 2, 4, 7, 10, 15, 20, 30, 40, 80, 127 };
const int SS_XG_CROSS_DELAYS[11] = { 1, 3, 5, 8, 11, 16, 21, 31, 41, 81, 128 };
static const int ROOM_SIZES[135] = {
	145, 232, 290, 377, 436, 523, 581, 668, 755, 813, 901, 959, 1046, 1133,
	1191, 1279, 1337, 1424, 1511, 1569, 1656, 1715, 1802, 1889, 1947, 2034,
	2094, 2180, 2267, 2325, 2412, 2500, 2558, 2645, 2732, 2790, 2877, 2965,
	3023, 3110, 3197, 3255, 3343, 3430, 3517, 3575, 3662, 3750, 3808, 3895,
	3982, 4069, 4127, 4215, 4302, 4389, 4476, 4534, 4622, 4709, 4797, 4883,
	4970, 5029, 5116, 5203, 5290, 5377, 5465, 5552, 5639, 5726, 5813, 5872,
	5959, 6046, 6133, 6220, 6308, 6395, 6511, 6598, 6686, 6773, 6860, 6947,
	7034, 7122, 7238, 7325, 7412, 7500, 7587, 7703, 7790, 7877, 7994, 8081,
	8168, 8284, 8374, 8488, 8575, 8691, 8779, 8895, 9011, 9098, 9215, 9331,
	9418, 9534, 9651, 9767, 9883, 9970, 10087, 10203, 10319, 10436, 10581,
	10697, 10814, 10930, 11046, 11191, 11308, 11453, 11569, 11715,
	11831, 11976, 12093, 12238, 12383
};
int ss_xg_room_line(int index) {
	const int i = index < 0 ? 0 : (index > 134 ? 134 : index);
	return (ROOM_SIZES[i] * TENTH_MS_COUNT) / 40960;
}
int ss_xg_room_tap(int index) {
	const int i = index < 0 ? 0 : (index > 134 ? 134 : index);
	return ((ROOM_SIZES[i] / 2) * TENTH_MS_COUNT) / 40960;
}
static const int ROOM_SCALES[45] = {
	1, 3, 4, 6, 7, 9, 10, 12, 14, 15, 17, 18, 20, 21, 23, 25, 26, 28, 29, 31,
	32, 34, 35, 37, 39, 40, 42, 43, 45, 46, 48, 50, 51, 53, 54, 56, 57, 59, 61,
	62, 64, 65, 67, 68, 70
};
int ss_xg_room_scaled(int samples, int size) {
	const int s = size < 0 ? 0 : (size > 44 ? 44 : size);
	return (samples * ROOM_SCALES[s]) / 10;
}
const int SS_XG_LIVENESS_SHIFTS[11] = { -40, -30, -20, -12, -6, 0, 10, 20, 32, 45, 60 };
double ss_xg_reflection_gain(double index) {
	return 0.5 * pow(10.0, -REFLECTION_DROP * exp(-index / DECAY_STEP));
}

/* ── Drive ───────────────────────────────────────────────────────────────── */

double ss_xg_drive_gain(int value) {
	const double coefficient = DRIVE_FLOOR + ((1 - DRIVE_FLOOR) * value) / 127;
	return coefficient * coefficient;
}
double ss_xg_drive_compensation(int value) {
	return ss_xg_drive_gain(value > COMPENSATED_DRIVE ? value : COMPENSATED_DRIVE) / ss_xg_drive_gain(value);
}
double ss_xg_edge_factor(int value) { return (255 - value) / 128.0; }
