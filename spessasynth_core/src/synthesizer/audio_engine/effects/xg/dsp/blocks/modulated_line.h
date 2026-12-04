/*
 * modulated_line.h
 * A delay line read by moving taps on the 44.1 kHz grid (the XG choruses, flangers,
 * symphonic, rotary, tremolo, auto pan). Each tap sits at base + depth*position +
 * depth2*position2 grid samples; the effect sets the positions per sample. A base or
 * depth change crossfades over 10 ms. Port of upstream
 * effects/xg/implementation/dsp/blocks/modulated_line.ts.
 */
#ifndef SS_XG_DSP_BLOCKS_MODULATED_LINE_H
#define SS_XG_DSP_BLOCKS_MODULATED_LINE_H

#include <stdbool.h>
#include "../../../dsp/delay_memory.h"
#include "../../../dsp/faded_read.h"

typedef struct {
	SS_DSPDelay *line;
	SS_DSPFadedGridRead *taps;
	unsigned tap_count;
	double *output, *position, *position2;
	double longest;
} SS_XGModulatedLine;

void ss_xg_modulated_line_init(SS_XGModulatedLine *m, double sampleRate, SS_DSPDelayMemory *memory,
                               unsigned taps, unsigned maxDelay, bool bandLimited);
void ss_xg_modulated_line_free(SS_XGModulatedLine *m);
void ss_xg_modulated_line_set_tap(SS_XGModulatedLine *m, unsigned tap, double base, double depth, double depth2);
void ss_xg_modulated_line_read(SS_XGModulatedLine *m, unsigned count);
void ss_xg_modulated_line_write(SS_XGModulatedLine *m, double x);
void ss_xg_modulated_line_clear(SS_XGModulatedLine *m);

#endif /* SS_XG_DSP_BLOCKS_MODULATED_LINE_H */
