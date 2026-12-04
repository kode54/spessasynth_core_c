/*
 * lfo.h
 * The vendor-neutral LFO phase ramp (-1..1 per cycle) and its shapes: the Sound
 * Canvas parabolic sine, a raised cosine, and the MU2000 bent triangle.
 * Port of upstream effects/dsp/lfo.ts.
 */
#ifndef SS_DSP_LFO_H
#define SS_DSP_LFO_H

typedef struct { double phase, increment, sr; } SS_DSPLfo;

void ss_dsp_lfo_init(SS_DSPLfo *l, double sr);
void ss_dsp_lfo_set_rate(SS_DSPLfo *l, double hz);
double ss_dsp_lfo_process(SS_DSPLfo *l);
void ss_dsp_lfo_clear(SS_DSPLfo *l);

/* The Sound Canvas LFO shape, phase -1..1. */
double ss_dsp_parabolic_sine(double phase);
/* Wrap a phase moved by an offset (-3..3) back to -1..1. */
double ss_dsp_wrap_phase(double phase);
/* A raised cosine: 0 at phase 0, 1 half a cycle later; Taylor within 1e-8 of cos. */
double ss_dsp_raised_cosine(double phase);
/* The MU2000 near-sine bent from the triangle: cubic (3t - t^3)/2, 1.2% third harmonic. */
double ss_dsp_bent_triangle(double phase);

#endif /* SS_DSP_LFO_H */
