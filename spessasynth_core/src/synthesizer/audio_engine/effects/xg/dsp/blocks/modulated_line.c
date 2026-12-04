/*
 * modulated_line.c
 * Port of upstream effects/xg/implementation/dsp/blocks/modulated_line.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "modulated_line.h"
#include "../conversion.h"

void ss_xg_modulated_line_init(SS_XGModulatedLine *m, double sampleRate, SS_DSPDelayMemory *memory,
                               unsigned taps, unsigned maxDelay, bool bandLimited) {
	const double step = sampleRate / SS_XG_GRID_RATE;
	m->longest = maxDelay;
	m->line = ss_dsp_delay_memory_line(memory, (unsigned)ceil(ceil(maxDelay) * step) + 2);
	m->tap_count = taps;
	m->taps = (SS_DSPFadedGridRead *)calloc(taps ? taps : 1, sizeof(SS_DSPFadedGridRead));
	m->output = (double *)calloc(taps ? taps : 1, sizeof(double));
	m->position = (double *)calloc(taps ? taps : 1, sizeof(double));
	m->position2 = (double *)calloc(taps ? taps : 1, sizeof(double));
	for(unsigned i = 0; i < taps; i++)
		ss_dsp_faded_grid_init(&m->taps[i], m->line, sampleRate, SS_XG_GRID_RATE, 1, bandLimited);
}
void ss_xg_modulated_line_free(SS_XGModulatedLine *m) {
	free(m->taps); free(m->output); free(m->position); free(m->position2);
	m->taps = NULL; m->output = NULL; m->position = NULL; m->position2 = NULL;
}
void ss_xg_modulated_line_set_tap(SS_XGModulatedLine *m, unsigned tap, double base, double depth, double depth2) {
	const double b = fmax(1, base);
	/* Types size the line for their taps; clamp defensively so a read never wraps. */
	if(b + depth + depth2 > m->longest) depth = fmax(0, m->longest - b - depth2);
	ss_dsp_faded_grid_set(&m->taps[tap], b, depth, depth2);
}
void ss_xg_modulated_line_read(SS_XGModulatedLine *m, unsigned count) {
	for(unsigned t = 0; t < count; t++)
		m->output[t] = ss_dsp_faded_grid_read(&m->taps[t], m->position[t], m->position2[t]);
}
void ss_xg_modulated_line_write(SS_XGModulatedLine *m, double x) { ss_dsp_delay_write(m->line, (float)x); }
void ss_xg_modulated_line_clear(SS_XGModulatedLine *m) {
	ss_dsp_delay_clear(m->line);
	memset(m->output, 0, m->tap_count * sizeof(double));
}
