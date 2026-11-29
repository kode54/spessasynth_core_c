/*
 * xg_variation_program.h
 * Base for the XG variation-only programs (S-YXG50 model). Port of upstream
 * effects/xg/implementation/dsp/{xg_variation_program,xg_stereo_variation_program}.ts.
 * Variation programs mirror the DLL's variation layout (coefficients 0x6d-0xbb,
 * taps 0x24-0x3e); each category adds its own input stage and coefficient rules.
 */
#ifndef SS_XG_VARIATION_PROGRAM_H
#define SS_XG_VARIATION_PROGRAM_H

#include "xg_dsp_program.h"

#ifdef __cplusplus
extern "C" {
#endif

#define XG_VAR_MEMORY_SIZE 131072
#define XG_INSERTION_INPUT_LEVEL (24.0 / 11.0)
#define XG_INSERTION_OUTPUT_GAIN (235.0 / 512.0)

/* The variation coefficient/address layout (0x6d-0xbb, 0x24-0x3e). */
extern const uint8_t XG_VAR_COEFFICIENT_LIST[79];
extern const uint8_t XG_VAR_ADDRESS_LIST[27];

/* Generic variation flow: prepare_input -> render -> advance_fade. */
void xg_variation_process(SS_XGDSPProgram *p, const float *input_left, const float *input_right,
                          float *output_left, float *output_right, int sample_count, bool is_insertion);

/* Category 0 (stereo) input stage: two-band EQ into var_input_*. */
void xg_var_stereo_prepare_input(SS_XGDSPProgram *p, const float *input_left, const float *input_right,
                                 int sample_count, double gain);
/* Category 0 push hook: derive LFO integers and rate-dependent coefficients. */
void xg_var_stereo_push_hook(SS_XGDSPProgram *p, const uint8_t *list, int count, int offset);

/* Shared converter helpers. */
void xg_var_design_damping(SS_XGDSPProgram *p, int damp, const uint8_t *list);
void xg_var_design_low_eq(SS_XGDSPProgram *p, int frequency, int gain, bool boosted);
void xg_var_design_high_eq(SS_XGDSPProgram *p, int frequency, int gain);
void xg_var_lfo_rate(SS_XGDSPProgram *p, int rate);
void xg_var_shape_smooth_lfo(SS_XGDSPProgram *p, const uint8_t *list, bool doubled);
uint16_t xg_var_amplitude_depth(int value);
uint16_t xg_var_pitch_depth(int value);

/* Scale-only input stage (variation programs without the stereo EQ). */
void xg_var_scale_prepare_input(SS_XGDSPProgram *p, const float *input_left, const float *input_right,
                                int sample_count, double gain);

/* Category-2 mono base (XGMonoVariationProgram). */
extern const uint8_t XG_VAR_MONO_UNWRITTEN[5];
void xg_var_mono_push_hook(SS_XGDSPProgram *p, const uint8_t *list, int count, int offset);
void xg_var_mix_mono(SS_XGDSPProgram *p, int sample_count);
void xg_var_filter_output(SS_XGDSPProgram *p, float *buffer, int sample_count);
void xg_var_mix_output(SS_XGDSPProgram *p, const float *buffer, float *output_left, float *output_right,
                       int sample_count, double output_gain);
void xg_var_mono_input_level(SS_XGDSPProgram *p);
void xg_var_mono_reset_state(SS_XGDSPProgram *p);

/* Category-3 filter base (XGFilterVariationProgram: auto wah, karaoke). */
extern const uint8_t XG_VAR_FILTER_UNWRITTEN[6];
void xg_var_filter_push_hook(SS_XGDSPProgram *p, const uint8_t *list, int count, int offset);

/* Category-1 phaser base (XGPhaserBase). */
extern const uint8_t XG_VAR_PHASER_UNWRITTEN[24];
void xg_var_phaser_push_hook(SS_XGDSPProgram *p, const uint8_t *list, int count, int offset);

#ifdef __cplusplus
}
#endif

#endif /* SS_XG_VARIATION_PROGRAM_H */