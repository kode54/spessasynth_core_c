#ifndef SS_DATTORRO_H
#define SS_DATTORRO_H

#if defined(_MSC_VER) && __has_include("spessasynth_exports.h")
#include "spessasynth_exports.h"
#elif !defined(SPESSASYNTH_EXPORTS)
#define SPESSASYNTH_EXPORTS
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Dattorro reverb: the pre v4.4.11 GS Reverb, tuned for Hall 2.
 * Port of upstream effects/gs/implementation/dsp/dattorro.ts (khoin's
 * DattorroReverbNode, public domain, adapted by spessasus).
 * Used as GS reverb character 8 (SpessaSynth extension macro "Spessa 1"). */
typedef struct {
	/* Params. preDelay is in samples (min 0, max sample rate - 1),
	 * preLPF, decay and gain are 0 to 1. */
	unsigned int preDelay;
	double preLPF, decay, gain;
	double sampleRate;
	/* State */
	double lp1, lp2, lp3;
	/* Separate LFO phases to allow safe wrapping at 2pi. */
	double excPhase1, excPhase2;
	unsigned int pDWrite, pDMask;
	float *pDelay;
	int taps[14];
	float *delayBuffers[12];
	int delayWrite[12], delayRead[12], delayMask[12];
} SS_DattorroReverb;

SS_DattorroReverb SPESSASYNTH_EXPORTS *ss_dattorro_reverb_create(double sampleRate);
void SPESSASYNTH_EXPORTS ss_dattorro_reverb_clear(SS_DattorroReverb *reverb);
void SPESSASYNTH_EXPORTS ss_dattorro_reverb_free(SS_DattorroReverb *reverb);

/* Processes the effect. Input is zero-based, the outputs are startIndex
 * based, and the result is ADDED to them. */
void SPESSASYNTH_EXPORTS ss_dattorro_reverb_process(SS_DattorroReverb *reverb,
                                                    const float *input,
                                                    float *outputLeft, float *outputRight,
                                                    int startIndex, int sampleCount);

#ifdef __cplusplus
}
#endif

#endif /* SS_DATTORRO_H */
