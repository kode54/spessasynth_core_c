/*
 * tapped_line.h
 * A delay line read by fixed taps on the 44.1 kHz grid (the XG delays, reverb lines
 * and pre delays, the reflection line). Later taps also read one grid sample after
 * them (High Damp). A tap change crossfades over 10 ms. Per sample: read, then write.
 * Port of upstream effects/xg/implementation/dsp/blocks/tapped_line.ts.
 */
#ifndef SS_XG_DSP_BLOCKS_TAPPED_LINE_H
#define SS_XG_DSP_BLOCKS_TAPPED_LINE_H

#include <stdbool.h>
#include "../../../dsp/delay_memory.h"
#include "../../../dsp/faded_read.h"

typedef struct {
	SS_DSPDelay *line;
	double step;
	SS_DSPFadedRead *taps;
	unsigned tap_count;
	SS_DSPFadedRead *later_reads;
	unsigned *later_taps;
	unsigned later_count;
	double *output, *later;
	unsigned count;
	bool later_on;
} SS_XGTappedLine;

/* band_limited: per-tap flags (length taps), or NULL for all false. */
void ss_xg_tapped_line_init(SS_XGTappedLine *t, double sampleRate, SS_DSPDelayMemory *memory,
                            unsigned taps, unsigned maxDelay,
                            const unsigned *later_taps, unsigned later_count,
                            const bool *band_limited);
void ss_xg_tapped_line_free(SS_XGTappedLine *t);
void ss_xg_tapped_line_set_tap(SS_XGTappedLine *t, unsigned tap, double samples);
void ss_xg_tapped_line_set_read_count(SS_XGTappedLine *t, unsigned count);
void ss_xg_tapped_line_set_later_reads(SS_XGTappedLine *t, bool on);
void ss_xg_tapped_line_read(SS_XGTappedLine *t);
void ss_xg_tapped_line_write(SS_XGTappedLine *t, double x);
void ss_xg_tapped_line_clear(SS_XGTappedLine *t);

#endif /* SS_XG_DSP_BLOCKS_TAPPED_LINE_H */
