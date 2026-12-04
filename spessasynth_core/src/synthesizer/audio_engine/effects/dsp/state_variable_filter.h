/*
 * state_variable_filter.h
 * A hardware's Chamberlin state variable filter turned back into its analog
 * prototype and designed again at the host rate (exact at the reference rate),
 * and a per-sample swept Chamberlin band pass. Both are SVFSections.
 * Port of upstream effects/dsp/state_variable_filter.ts.
 */
#ifndef SS_DSP_STATE_VARIABLE_FILTER_H
#define SS_DSP_STATE_VARIABLE_FILTER_H

#include "svf_section.h"

/* The Sound Canvas amp simulators run theirs at 32 kHz, the MU2000 auto wah at 44.1 kHz. */
typedef struct { SS_DSPSVF svf; double referenceRate; } SS_DSPStateVariableFilter;
typedef struct { SS_DSPSVF svf; double scale; } SS_DSPChamberlinBandPass;

void ss_dsp_svf_filter_init(SS_DSPStateVariableFilter *f, double sr, double referenceRate);
void ss_dsp_svf_filter_highpass(SS_DSPStateVariableFilter *f, double frequency, double q);
void ss_dsp_svf_filter_lowpass(SS_DSPStateVariableFilter *f, double frequency, double q);

void ss_dsp_chamberlin_init(SS_DSPChamberlinBandPass *b, double sr, double referenceRate);
/* f is the Chamberlin frequency coefficient F (0-1), q its damping (1/resonance). */
void ss_dsp_chamberlin_set(SS_DSPChamberlinBandPass *b, double f, double q);

#endif /* SS_DSP_STATE_VARIABLE_FILTER_H */
