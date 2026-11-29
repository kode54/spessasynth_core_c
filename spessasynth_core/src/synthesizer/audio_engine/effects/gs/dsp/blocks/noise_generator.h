/*
 * noise_generator.h
 * Lo-Fi 2's noise sources -- white (or "pink": the white times a 500 Hz saw),
 * the disc's clicks and the hum -- each through its own low pass and level,
 * with the hardware program's own phase arithmetic on a 32 kHz clock.  Port of
 * upstream effects/gs/implementation/dsp/blocks/noise_generator.ts, including
 * the Cut/LPF column filter setters the shaper chains share.
 */
#ifndef SS_GS_BLOCKS_NOISE_GENERATOR_H
#define SS_GS_BLOCKS_NOISE_GENERATOR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "first_order_filter.h"

typedef struct {
	SS_GSFirstOrder whiteFilter, discFilter, humFilter;
	/* The 32 kHz clock: 32 kHz samples per host sample. */
	double scale;
	double untilTick;
	/* The saw, hum and disc phases, in the program's own float arithmetic. */
	double saw, hum, disc[2];
	int discTrack;
	double sawWord, humWord, discWord;
	bool pink, random;
	double whiteLevel, discLevel, humLevel;
	/* The white noise recursion's last two values, its gain at the host rate
	 * (the same noise density as at 32 kHz) and whether the recursion itself
	 * can run (it loops every 89843 samples, which gets short at high rates). */
	double white1, white2, whiteGain;
	int whiteAge;
	bool exactWhite;
	uint32_t random32;
	double output;
} SS_LoFiNoise;

void ss_lofi_noise_init(SS_LoFiNoise *n, double sample_rate);
/** Sets a first order low pass from the Cut and LPF columns' bytes (the corner
 *  of the pole, the DC gain of the taps).  @param off whether the last step
 *  (13.5 kHz) bypasses the filter. */
void ss_gs_column_low_pass(SS_GSFirstOrder *f, int value, bool off);
/** Sets a first order high pass from the Cut column's bytes (its taps are
 *  128 - A over 128, the same pole). */
void ss_gs_column_high_pass(SS_GSFirstOrder *f, int value);
/** @param pink the "pink" noise instead of the white; @param lowPass the LPF
 *  column value; @param level the level as a gain. */
void ss_lofi_noise_set_white(SS_LoFiNoise *n, bool pink, int low_pass, double level);
/** @param type the disc type (0-3: LP, EP, SP, RND). */
void ss_lofi_noise_set_disc(SS_LoFiNoise *n, int type, int low_pass, double level);
/** @param type the hum type (0 50 Hz, 1 60 Hz). */
void ss_lofi_noise_set_hum(SS_LoFiNoise *n, int type, int low_pass, double level);
/** Steps the phases on the 32 kHz clock and mixes the three sources. */
double ss_lofi_noise_process(SS_LoFiNoise *n);
void ss_lofi_noise_clear(SS_LoFiNoise *n);

#endif /* SS_GS_BLOCKS_NOISE_GENERATOR_H */
