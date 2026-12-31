#ifndef SS_REVERB_H
#define SS_REVERB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(_MSC_VER) && __has_include("spessasynth_exports.h")
#include "spessasynth_exports.h"
#elif !defined(SPESSASYNTH_EXPORTS)
#define SPESSASYNTH_EXPORTS
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* The default GS reverb: a Sound Canvas VA model (mono input through a DC
 * blocker and PRE-LPF into a pre delay, four allpass diffusers, two tanks,
 * stereo output taps; the two delay characters are a feedback delay line).
 * Character 8 (macro 8, "Spessa 1") is a SpessaSynth extension: the pre
 * v4.4.11 GS reverb (a Dattorro reverb tuned as Hall 2). See dattorro.h.
 * Opaque; the implementation lives in reverb.c. */
typedef struct SS_Reverb SS_Reverb;

SS_Reverb SPESSASYNTH_EXPORTS *ss_reverb_create(double sampleRate, int maxBufferSize);
void SPESSASYNTH_EXPORTS ss_reverb_reset(SS_Reverb *reverb);
void SPESSASYNTH_EXPORTS ss_reverb_clear(SS_Reverb *reverb);
void SPESSASYNTH_EXPORTS ss_reverb_free(SS_Reverb *reverb);

void SPESSASYNTH_EXPORTS ss_reverb_set_delay_feedback(SS_Reverb *reverb, unsigned char delayFeedback);
void SPESSASYNTH_EXPORTS ss_reverb_set_character(SS_Reverb *reverb, unsigned char character);
void SPESSASYNTH_EXPORTS ss_reverb_set_time(SS_Reverb *reverb, unsigned char time);
void SPESSASYNTH_EXPORTS ss_reverb_set_pre_delay_time(SS_Reverb *reverb, unsigned char preDelayTime);
void SPESSASYNTH_EXPORTS ss_reverb_set_level(SS_Reverb *reverb, unsigned char level);
void SPESSASYNTH_EXPORTS ss_reverb_set_pre_lowpass(SS_Reverb *reverb, unsigned char preLowpass);
void SPESSASYNTH_EXPORTS ss_reverb_set_macro(SS_Reverb *reverb, unsigned char value);

/* Processes the effect and ADDS it to the output buffers. */
void SPESSASYNTH_EXPORTS ss_reverb_process(SS_Reverb *reverb,
                                           const float *input,
                                           float *outputL, float *outputR,
                                           int sample_count);

#ifdef __cplusplus
}
#endif

#endif /* SS_REVERB_H */