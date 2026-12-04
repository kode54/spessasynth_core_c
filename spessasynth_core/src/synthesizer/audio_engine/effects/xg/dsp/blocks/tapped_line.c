/*
 * tapped_line.c
 * Port of upstream effects/xg/implementation/dsp/blocks/tapped_line.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "tapped_line.h"
#include "../conversion.h"

void ss_xg_tapped_line_init(SS_XGTappedLine *t, double sampleRate, SS_DSPDelayMemory *memory,
                            unsigned taps, unsigned maxDelay,
                            const unsigned *later_taps, unsigned later_count,
                            const bool *band_limited) {
	t->step = sampleRate / SS_XG_GRID_RATE;
	/* The later reads reach one grid sample further. */
	t->line = ss_dsp_delay_memory_line(memory,
		(unsigned)ceil((maxDelay + (later_count > 0 ? 1 : 0)) * t->step) + 2);
	t->tap_count = taps;
	t->later_count = later_count;
	t->taps = (SS_DSPFadedRead *)calloc(taps ? taps : 1, sizeof(SS_DSPFadedRead));
	t->later_reads = (SS_DSPFadedRead *)calloc(later_count ? later_count : 1, sizeof(SS_DSPFadedRead));
	t->later_taps = (unsigned *)calloc(later_count ? later_count : 1, sizeof(unsigned));
	t->output = (double *)calloc(taps ? taps : 1, sizeof(double));
	t->later = (double *)calloc(later_count ? later_count : 1, sizeof(double));
	for(unsigned i = 0; i < taps; i++)
		ss_dsp_faded_init(&t->taps[i], t->line, sampleRate, band_limited ? band_limited[i] : false);
	for(unsigned i = 0; i < later_count; i++) {
		t->later_taps[i] = later_taps[i];
		ss_dsp_faded_init(&t->later_reads[i], t->line, sampleRate,
		                  band_limited ? band_limited[later_taps[i]] : false);
	}
	t->count = taps;
	t->later_on = true;
}
void ss_xg_tapped_line_free(SS_XGTappedLine *t) {
	free(t->taps); free(t->later_reads); free(t->later_taps);
	free(t->output); free(t->later);
	t->taps = NULL; t->later_reads = NULL; t->later_taps = NULL;
	t->output = NULL; t->later = NULL;
}
void ss_xg_tapped_line_set_tap(SS_XGTappedLine *t, unsigned tap, double samples) {
	/* The taps read before the line's input is written: one host sample old. */
	const double delay = fmax(1, samples) * t->step - 1;
	ss_dsp_faded_set(&t->taps[tap], delay);
	for(unsigned i = 0; i < t->later_count; i++)
		if(t->later_taps[i] == tap) ss_dsp_faded_set(&t->later_reads[i], delay + t->step);
}
void ss_xg_tapped_line_set_read_count(SS_XGTappedLine *t, unsigned count) { t->count = count; }
void ss_xg_tapped_line_set_later_reads(SS_XGTappedLine *t, bool on) { t->later_on = on; }
void ss_xg_tapped_line_read(SS_XGTappedLine *t) {
	for(unsigned i = 0; i < t->count; i++) t->output[i] = ss_dsp_faded_read(&t->taps[i]);
	if(!t->later_on) return;
	for(unsigned i = 0; i < t->later_count; i++) t->later[i] = ss_dsp_faded_read(&t->later_reads[i]);
}
void ss_xg_tapped_line_write(SS_XGTappedLine *t, double x) { ss_dsp_delay_write(t->line, (float)x); }
void ss_xg_tapped_line_clear(SS_XGTappedLine *t) {
	ss_dsp_delay_clear(t->line);
	memset(t->output, 0, t->tap_count * sizeof(double));
	memset(t->later, 0, t->later_count * sizeof(double));
}
