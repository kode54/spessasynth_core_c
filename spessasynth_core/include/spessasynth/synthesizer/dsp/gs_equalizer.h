#ifndef SS_GS_EQUALIZER_H
#define SS_GS_EQUALIZER_H

#include <stdbool.h>
#include <stdint.h>

#if defined(_MSC_VER) && __has_include("spessasynth_exports.h")
#include "spessasynth_exports.h"
#elif !defined(SPESSASYNTH_EXPORTS)
#define SPESSASYNTH_EXPORTS
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* The default GS system equalizer: two first-order shelving bands whose
 * corners are fixed pairs measured on the SC-88 (225/425 Hz low, 3000/6000 Hz
 * high), each with a 0..127 gain where 64 is unity and the range is +/-12 dB.
 * Opaque; the implementation lives in gs_equalizer.c. */
typedef struct SS_GSEqualizer SS_GSEqualizer;

SS_GSEqualizer SPESSASYNTH_EXPORTS *ss_gs_equalizer_create(uint32_t sampleRate);
void SPESSASYNTH_EXPORTS ss_gs_equalizer_free(SS_GSEqualizer *equalizer);

/* Zeros the filter state and restores the four parameters to their defaults
 * (frequency selector 0, gain 64 == unity). */
void SPESSASYNTH_EXPORTS ss_gs_equalizer_reset(SS_GSEqualizer *equalizer);

/* The GS SysEx a2 == 0x02 parameter group, a3 0..3 selects which one. */
void SPESSASYNTH_EXPORTS ss_gs_equalizer_set_low_frequency(SS_GSEqualizer *equalizer, int value);
void SPESSASYNTH_EXPORTS ss_gs_equalizer_set_low_gain(SS_GSEqualizer *equalizer, int value);
void SPESSASYNTH_EXPORTS ss_gs_equalizer_set_high_frequency(SS_GSEqualizer *equalizer, int value);
void SPESSASYNTH_EXPORTS ss_gs_equalizer_set_high_gain(SS_GSEqualizer *equalizer, int value);

/* Processes the effect and ADDS it to the output buffers: the inputs always
 * start at index 0, the output is written from startIndex. */
void SPESSASYNTH_EXPORTS ss_gs_equalizer_process(SS_GSEqualizer *equalizer,
                                                 const float *inputLeft, const float *inputRight,
                                                 float *outputLeft, float *outputRight,
                                                 int startIndex, int sampleCount);

#ifdef __cplusplus
}
#endif

#endif /* SS_GS_EQUALIZER_H */
