#ifndef SS_DELAY_H
#define SS_DELAY_H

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

/* The default GS delay: a Sound Canvas VA model (mono input through a DC
 * blocker and PRE-LPF into one delay line with three taps — center, left,
 * right; the center always feeds back at the center time). Opaque; the
 * implementation lives in delay.c. */
typedef struct SS_Delay SS_Delay;

SS_Delay SPESSASYNTH_EXPORTS *ss_delay_create(double sample_rate, int max_buffer_size);
void SPESSASYNTH_EXPORTS ss_delay_reset(SS_Delay *delay);
void SPESSASYNTH_EXPORTS ss_delay_clear(SS_Delay *delay);
void SPESSASYNTH_EXPORTS ss_delay_free(SS_Delay *delay);

void SPESSASYNTH_EXPORTS ss_delay_process(SS_Delay *delay,
                                          const float *input,
                                          float *outputL, float *outputR,
                                          float *reverb,
                                          int sample_count);

void SPESSASYNTH_EXPORTS ss_delay_set_send_level_to_reverb(SS_Delay *delay, unsigned char value);
void SPESSASYNTH_EXPORTS ss_delay_set_pre_lowpass(SS_Delay *delay, unsigned char value);
void SPESSASYNTH_EXPORTS ss_delay_set_level_right(SS_Delay *delay, unsigned char value);
void SPESSASYNTH_EXPORTS ss_delay_set_level(SS_Delay *delay, unsigned char value);
void SPESSASYNTH_EXPORTS ss_delay_set_level_center(SS_Delay *delay, unsigned char value);
void SPESSASYNTH_EXPORTS ss_delay_set_level_left(SS_Delay *delay, unsigned char value);
void SPESSASYNTH_EXPORTS ss_delay_set_feedback(SS_Delay *delay, unsigned char value);
void SPESSASYNTH_EXPORTS ss_delay_set_time_ratio_right(SS_Delay *delay, unsigned char value);
void SPESSASYNTH_EXPORTS ss_delay_set_time_ratio_left(SS_Delay *delay, unsigned char value);
void SPESSASYNTH_EXPORTS ss_delay_set_time_center(SS_Delay *delay, unsigned char value);
void SPESSASYNTH_EXPORTS ss_delay_set_macro(SS_Delay *delay, unsigned char value);

#ifdef __cplusplus
}
#endif

#endif /* SS_DELAY_H */