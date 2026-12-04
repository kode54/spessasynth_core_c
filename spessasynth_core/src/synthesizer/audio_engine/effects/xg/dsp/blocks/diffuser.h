/*
 * diffuser.h
 * A Schroeder allpass (z^-D - g)/(1 - g z^-D): the density stages of the space
 * types. Its delay sits on the 44.1 kHz grid; a new delay or on/off crossfades over
 * 10 ms. Port of upstream effects/xg/implementation/dsp/blocks/diffuser.ts.
 */
#ifndef SS_XG_DSP_BLOCKS_DIFFUSER_H
#define SS_XG_DSP_BLOCKS_DIFFUSER_H

#include <stdbool.h>
#include "../../../dsp/delay_memory.h"
#include "../../../dsp/faded_read.h"

typedef struct {
	SS_DSPDelay *line;
	SS_DSPFadedRead read;
	double step, fadeStep;
	double gain;
	bool on;
	double weight;   /* output weight, -1 until the first sample after clear */
} SS_XGDiffuser;

void ss_xg_diffuser_init(SS_XGDiffuser *d, double sampleRate, SS_DSPDelayMemory *memory,
                         unsigned maxDelay, bool bandLimited);
void ss_xg_diffuser_set(SS_XGDiffuser *d, double samples, double gain, bool on);
double ss_xg_diffuser_process(SS_XGDiffuser *d, double x);
void ss_xg_diffuser_clear(SS_XGDiffuser *d);

#endif /* SS_XG_DSP_BLOCKS_DIFFUSER_H */
