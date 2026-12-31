#ifndef SS_CHORUS_H
#define SS_CHORUS_H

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

/* The default GS chorus: a Sound Canvas VA model (mono input through a DC
 * blocker and PRE-LPF into one delay line, read at two places a triangle LFO
 * moves in opposite directions; linear interpolation like the hardware).
 * Opaque; the implementation lives in chorus.c. */
typedef struct SS_Chorus SS_Chorus;

SS_Chorus SPESSASYNTH_EXPORTS *ss_chorus_create(double sampleRate, int maxBufferSize);
void SPESSASYNTH_EXPORTS ss_chorus_reset(SS_Chorus *chorus);
void SPESSASYNTH_EXPORTS ss_chorus_clear(SS_Chorus *chorus);
void SPESSASYNTH_EXPORTS ss_chorus_free(SS_Chorus *chorus);

void SPESSASYNTH_EXPORTS ss_chorus_set_send_level_to_reverb(SS_Chorus *chorus, unsigned char value);
void SPESSASYNTH_EXPORTS ss_chorus_set_send_level_to_delay(SS_Chorus *chorus, unsigned char value);
void SPESSASYNTH_EXPORTS ss_chorus_set_pre_lowpass(SS_Chorus *chorus, unsigned char value);
void SPESSASYNTH_EXPORTS ss_chorus_set_depth(SS_Chorus *chorus, unsigned char value);
void SPESSASYNTH_EXPORTS ss_chorus_set_delay(SS_Chorus *chorus, unsigned char value);
void SPESSASYNTH_EXPORTS ss_chorus_set_feedback(SS_Chorus *chorus, unsigned char value);
void SPESSASYNTH_EXPORTS ss_chorus_set_rate(SS_Chorus *chorus, unsigned char value);
void SPESSASYNTH_EXPORTS ss_chorus_set_level(SS_Chorus *chorus, unsigned char value);
void SPESSASYNTH_EXPORTS ss_chorus_set_macro(SS_Chorus *chorus, unsigned char value);

/* True when the chorus sends to the delay bus (send level to delay > 0). */
bool SPESSASYNTH_EXPORTS ss_chorus_has_delay_send(const SS_Chorus *chorus);

/* Processes the effect and ADDS it to the output buffers. outputReverb and
 * outputDelay receive the mono send (left+right) before the level; either may
 * be NULL. */
void SPESSASYNTH_EXPORTS ss_chorus_process(SS_Chorus *chorus,
                                           const float *input,
                                           float *outputL, float *outputR,
                                           float *outputReverb,
                                           float *outputDelay,
                                           int sample_count);

#ifdef __cplusplus
}
#endif

#endif /* SS_CHORUS_H */