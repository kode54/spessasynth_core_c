/*
 * lfo.h
 * The ramp LFO: phase -1..1 per cycle; the triangle is its absolute value.
 * Port of upstream effects/gs/implementation/dsp/blocks/lfo.ts.
 */
#ifndef SS_GS_BLOCKS_LFO_H
#define SS_GS_BLOCKS_LFO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct { double phase, increment, sr; } SS_GSLfo;

void ss_gs_lfo_init(SS_GSLfo *l, double sr);
void ss_gs_lfo_set_rate(SS_GSLfo *l, double hz);
double ss_gs_lfo_process(SS_GSLfo *l);
void ss_gs_lfo_clear(SS_GSLfo *l);

#endif /* SS_GS_BLOCKS_LFO_H */
