/*
 * allpass_chain.h
 * The phaser's chain of first order all-passes sharing one coefficient, between
 * fixed one-44.1 kHz-sample lags, with feedback solved per sample. SampleLag is one
 * such lag. Port of upstream effects/xg/implementation/dsp/blocks/allpass_chain.ts.
 */
#ifndef SS_XG_DSP_BLOCKS_ALLPASS_CHAIN_H
#define SS_XG_DSP_BLOCKS_ALLPASS_CHAIN_H

typedef struct { double a, state; } SS_XGSampleLag;
void ss_xg_sample_lag_init(SS_XGSampleLag *l, double sampleRate);
double ss_xg_sample_lag_process(SS_XGSampleLag *l, double x);
void ss_xg_sample_lag_clear(SS_XGSampleLag *l);

typedef struct {
	double *taps, *states;
	unsigned length, stages, maxStages, lagsBefore, lagsAfter;
	double scale, lag, swept, feedback;
} SS_XGAllpassChain;

void ss_xg_allpass_chain_init(SS_XGAllpassChain *c, double sampleRate,
                              unsigned maxStages, unsigned lagsBefore, unsigned lagsAfter);
void ss_xg_allpass_chain_free(SS_XGAllpassChain *c);
void ss_xg_allpass_chain_set_stages(SS_XGAllpassChain *c, unsigned stages);
void ss_xg_allpass_chain_set_feedback(SS_XGAllpassChain *c, double gain);
void ss_xg_allpass_chain_set_coefficient(SS_XGAllpassChain *c, double oneMinusA);
double ss_xg_allpass_chain_process(SS_XGAllpassChain *c, double x);
void ss_xg_allpass_chain_clear(SS_XGAllpassChain *c);

#endif /* SS_XG_DSP_BLOCKS_ALLPASS_CHAIN_H */
