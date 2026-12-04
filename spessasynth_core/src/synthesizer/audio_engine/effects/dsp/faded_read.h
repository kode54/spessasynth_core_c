/*
 * faded_read.h
 * A read whose delay crossfades when it changes (old fades out, new fades in, so a
 * change while playing does not click). A change waits for a running fade; it applies
 * at once on an empty line or when the read paused. FadedRead wraps a FixedRead,
 * FadedGridRead a GridRead. Port of upstream effects/dsp/faded_read.ts.
 */
#ifndef SS_DSP_FADED_READ_H
#define SS_DSP_FADED_READ_H

#include <stdbool.h>
#include <stdint.h>
#include "delay_line.h"
#include "fixed_read.h"
#include "grid_read.h"

#define SS_DSP_FADE_SECONDS 0.01

typedef struct {
	SS_DSPDelay *line;
	SS_DSPFixedRead a, b;
	SS_DSPFixedRead *current, *previous;
	bool changing, waiting;
	uint32_t seen;
	double gain, step;
	double delay;
} SS_DSPFadedRead;

void ss_dsp_faded_init(SS_DSPFadedRead *f, SS_DSPDelay *line, double sampleRate, bool bandLimited);
void ss_dsp_faded_set(SS_DSPFadedRead *f, double delay);
double ss_dsp_faded_read(SS_DSPFadedRead *f);

typedef struct {
	SS_DSPDelay *line;
	SS_DSPGridRead a, b;
	SS_DSPGridRead *current, *previous;
	bool changing, waiting;
	uint32_t seen;
	double gain, step;
	double base, depth, depth2;
} SS_DSPFadedGridRead;

void ss_dsp_faded_grid_init(SS_DSPFadedGridRead *f, SS_DSPDelay *line, double sampleRate,
                            double gridRate, int offset, bool bandLimited);
void ss_dsp_faded_grid_set(SS_DSPFadedGridRead *f, double base, double depth, double depth2);
/* Take new settings without a fade. */
void ss_dsp_faded_grid_jump(SS_DSPFadedGridRead *f, double base, double depth);
double ss_dsp_faded_grid_read(SS_DSPFadedGridRead *f, double position, double position2);

#endif /* SS_DSP_FADED_READ_H */
