/*
 * conversion.c
 * Port of upstream effects/gs/implementation/dsp/conversion.ts.
 */
#include <math.h>
#include <stdint.h>

#include "conversion.h"
#include "conversion_table.h"

double ss_efx_conversion(int value, int column) {
	if(value < 0) value = 0;
	if(value > 127) value = 127;
	return CONVERSION_TABLE[value][column];
}
double ss_efx_lfo_rate(double hz) {
	/* Quantize to the hardware's phase increment step. */
	return (2.0 * floor((hz * 16777216.0) / 16000.0 / 2.0) * 16000.0) / 16777216.0;
}
double ss_efx_rate1(int value) {
	return ss_efx_lfo_rate(ss_efx_conversion(value, SS_EFX_COL_RATE1));
}
double ss_efx_rate2(int value) {
	return ss_efx_lfo_rate(ss_efx_conversion(value, SS_EFX_COL_RATE2));
}
double ss_efx_modulation_depth(int value) {
	return (25395.0 * (exp(0.00546 * value) - 1.0)) / 2048.0;
}
double ss_efx_pre_delay(int value) {
	return floor(ss_efx_conversion(value, SS_EFX_COL_PRE_DLY) * 32.0) / 32.0;
}
double ss_efx_cutoff(int value) {
	return ss_efx_conversion(value, SS_EFX_COL_CUT);
}
double ss_efx_chorus_phase(int value) {
	const double degrees = 2.0 * value;
	return degrees < 180.0 ? degrees : 180.0;
}
double ss_efx_feedback_gain(int value) {
	int percent = (value - 64) * 2;
	if(percent < -98) percent = -98;
	if(percent > 98) percent = 98;
	/* Truncating toward zero, like the hardware's byte. */
	return (double)((percent * 127) / 100) / 128.0;
}

static double ss_efx_delay_time(int column, int value) {
	const double samples = floor(ss_efx_conversion(value, column) * 32.0);
	return (samples < 1.0 ? 1.0 : samples) / 32.0;
}
double ss_efx_delay1(int value) {
	return ss_efx_delay_time(SS_EFX_COL_DLY1, value);
}
double ss_efx_delay2(int value) {
	return ss_efx_delay_time(SS_EFX_COL_DLY2, value);
}
double ss_efx_delay3(int value) {
	return ss_efx_delay_time(SS_EFX_COL_DLY3, value);
}
double ss_efx_delay4(int value) {
	return ss_efx_delay_time(SS_EFX_COL_DLY4, value);
}
double ss_efx_azimuth(int value) {
        return ss_efx_conversion(value, SS_EFX_COL_AZIM);
}
double ss_efx_hf_damp(int value) {
	if(value >= 120) return INFINITY;
	return ss_efx_conversion(value, SS_EFX_COL_HF);
}

double ss_efx_reverb_time(int value) {
	return floor((0x5f00 * (double)value) / 127.0) / 32768.0;
}

/* The pitch shifters' fine column is clamped to -100..100 cents, the total
 * cents to -2400..1200 (a coarse at either end of its 40-76 range). */
double ss_efx_pitch_ratio(int coarse, int fine) {
	if(fine < 14) fine = 14;
	if(fine > 114) fine = 114;
	double cents = (double)(coarse - 64) * 100.0 + (double)(fine - 64) * 2.0;
	if(cents < -2400) cents = -2400;
	if(cents > 1200) cents = 1200;
	return pow(2.0, cents / 1200.0);
}

/* The window's speed by mode, in 32 kHz samples per 64 ms. */
static const int PITCH_SPEEDS[5] = { 8, 6, 4, 3, 2 };
double ss_efx_ring_frequency(int value) {
	const double hz = 440.0 * pow(2.0, ((double)value - 69.0) / 12.0);
	double step = floor((hz * 65536.0) / 16000.0);
	if(step > 32767.0) step = 32767.0;
	return (step * 16000.0) / 65536.0;
}
double ss_efx_pitch_window(int mode) {
	if(mode < 0) mode = 0;
	if(mode > 4) mode = 4;
	return (64.0 * 8.0) / (double)PITCH_SPEEDS[mode];
}

/* Fb P.Shifter's feedback: the same percent law as the delays' (feedbackGain),
 * which the header already spells out for the delays' positive loop. */
double ss_efx_pitch_feedback_gain(int value) {
	return ss_efx_feedback_gain(value);
}

/* The acceleration words: the slew step per 32 kHz sample over 2^18, in 16
 * groups of 8 values.  The Accl column only displays these (it is not even
 * monotonic in them). */
static const int ACCELERATION_WORDS[16] = {
	1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 12, 16, 32, 64, 128, 255
};
double ss_efx_slew_time(int value) {
	if(value < 0) value = 0;
	if(value > 127) value = 127;
	return 8.192 / (double)ACCELERATION_WORDS[value >> 3];
}

static const uint8_t RESONANCES[128] = {
	0, 1, 1, 2, 3, 3, 4, 4, 5, 6, 6, 7, 8, 8, 9, 10, 10, 11, 12, 12, 13, 14, 15, 15, 16, 17, 17, 18, 19, 20, 20, 21,
	22, 22, 23, 24, 25, 26, 26, 27, 28, 29, 29, 30, 31, 32, 33, 33, 34, 35, 36, 37, 37, 38, 39, 40, 41, 42, 42, 43,
	44, 45, 46, 47, 48, 49, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69,
	70, 71, 72, 73, 74, 75, 76, 77, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89, 90, 92, 93, 94, 95, 96, 97, 98, 100,
	101, 102, 103, 104, 105, 107, 108, 109, 110, 112, 113, 114
};
double ss_efx_resonance_gain(int value) {
	if(value < 0) value = 0;
	if(value > 127) value = 127;
	return (double)RESONANCES[value] / 128.0;
}
