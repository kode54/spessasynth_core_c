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
