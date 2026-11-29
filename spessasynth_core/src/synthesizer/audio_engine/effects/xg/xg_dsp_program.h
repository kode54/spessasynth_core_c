/*
 * xg_dsp_program.h
 * The base for the XG DSP programs (S-YXG50 model). Port of upstream
 * effects/xg/implementation/dsp/xg_dsp_program.ts. Parameter converters write
 * 16-bit coefficient and address words into word RAMs; only the words named in
 * each converter's push list reach the DSP. Address words are 44.1 kHz samples
 * scaled to the host rate. The delay memory belongs to the effect block and is
 * shared by its processors (one runs at a time).
 */
#ifndef SS_XG_DSP_PROGRAM_H
#define SS_XG_DSP_PROGRAM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define XG_DSP_SAMPLE_RATE 44100.0
#define XG_COEFFICIENT_COUNT 192
#define XG_ADDRESS_COUNT 64
#define XG_CONTROL_TICK 0.01
#define XG_FADE_STEP (1.0 / 32.0)
#define XG_BOOST 1.414199948310852f
#define XG_STEREO_SEND_LEVEL 0.5
#define XG_VARIATION_INPUT_LEVEL (181.0 / 64.0)
#define XG_RETURN_GAIN (182.0 / 512.0 / 0.7071067811865476)
#define XG_PHASE_MASK 0x7fffff
#define XG_TRIANGLE_PEAK 4194304.0
#define XG_TRIANGLE_SCALE (1.0 / XG_TRIANGLE_PEAK)

/* Filter shapes. */
typedef enum {
	XG_FILTER_LOWPASS, XG_FILTER_HIGHPASS, XG_FILTER_LOWSHELF,
	XG_FILTER_LOWSHELF_BOOSTED, XG_FILTER_HIGHSHELF, XG_FILTER_GAIN,
	XG_FILTER_PEAKING
} XGFilterShape;

typedef struct SS_XGDSPProgram {
	uint32_t type;
	int16_t params[16];
	uint16_t coefficient_words[XG_COEFFICIENT_COUNT];
	uint16_t address_words[XG_ADDRESS_COUNT];
	float coefficients[XG_COEFFICIENT_COUNT];
	int32_t taps[XG_ADDRESS_COUNT];
	double sample_rate;
	int max_buffer_size;
	float rate_ratio, rate_inverse;
	float *memory;
	size_t mask;
	int pointer;
	float input_level;
	bool insertion, push_enabled;
	int category;
	double address_scale;
	int tick_length, tick_counter;
	double first_order[3];

	/* Per-program preset and converter lists. */
	const uint16_t *words;
	const uint16_t *defaults;
	const uint8_t *coefficient_list;
	size_t coefficient_list_count;
	const uint8_t *address_list;
	size_t address_list_count;
	const uint8_t *init_order;
	size_t init_order_count;
	const uint8_t *connection_parameters;
	size_t connection_parameters_count;
	int16_t ranges[16][2]; /* [min,max]; min==-1 means default 0..127 */

	void (*convert)(struct SS_XGDSPProgram *p, int param);
	void (*process)(struct SS_XGDSPProgram *p,
	                const float *input_left, const float *input_right,
	                float *output_left, float *output_right,
	                int sample_count, bool is_insertion);
	void (*reset_state)(struct SS_XGDSPProgram *p);
	/* Called after every coefficient push (upstream's virtual pushCoefficients);
	 * the chorus derives its integer LFO parameters here. NULL for most. */
	void (*push_hook)(struct SS_XGDSPProgram *p, const uint8_t *list, int count, int offset);

	/* Variation programs (XGVariationProgram): prepare_input fills var_input_*
	 * from the block input, render runs the routine on it. process is the
	 * generic variation flow (xg_variation_process). */
	float *var_input_left;
	float *var_input_right;
	double var_eq_state[6];
	/* Category-2 mono base (XGMonoVariationProgram): mono sum + dry copies and
	 * the input/output filter states. */
	float *var_mono;
	float *var_dry_left;
	float *var_dry_right;
	double mono_x, mono_y, mono_shelf_y;
	double post_x, post_y, peak_x2, peak_y, peak_y2, post_shelf_y;
	uint32_t lfo_phase;
	int lfo_step, lfo_step2;
	int lfo_offset1, lfo_offset2, lfo_offset3, lfo_offset4, lfo_offset5, lfo_offset6;
	int wah_step; /* category 3 (auto wah/karaoke) LFO step */
	int sweep_step, sweep_offset; /* category 1 (phaser) LFO step/offset */
	void (*prepare_input)(struct SS_XGDSPProgram *p, const float *input_left,
	                      const float *input_right, int sample_count, double gain);
	void (*render)(struct SS_XGDSPProgram *p, float *output_left, float *output_right,
	               int sample_count, double output_gain);
	/* Coefficients the category's rules never write; preserved across pushes. */
	const uint8_t *unwritten;
	size_t unwritten_count;
} SS_XGDSPProgram;

/* Rounding helpers matching the original's x87 24-bit truncating FPU. */
double xg_chop32(double value);
float xg_biased_round(double value);
float xg_word_to_float(uint16_t word, int mode);
int xg_to_signed16(uint16_t value);
uint32_t xg_triangle(uint32_t u);

/* Program lifecycle. */
void xg_program_init(SS_XGDSPProgram *p, double sample_rate, int max_buffer_size,
                     float *memory, size_t memory_length, int category);
void xg_program_reset(SS_XGDSPProgram *p);
void xg_program_set_parameter(SS_XGDSPProgram *p, int param, int value);
void xg_program_update_connection(SS_XGDSPProgram *p, bool is_insertion);

/* Converter helpers (operate on the word RAMs and push to the DSP). */
void xg_push_coefficients(SS_XGDSPProgram *p, const uint8_t *list, int count, int offset);
void xg_push_addresses(SS_XGDSPProgram *p, const uint8_t *list, int count, int offset);
float xg_raw_coefficient(SS_XGDSPProgram *p, int index);
int xg_mix_index(SS_XGDSPProgram *p);
uint16_t xg_feedback_word(int level);
uint16_t xg_phase_word(int value);
uint16_t xg_to_address_10us(int value);
uint16_t xg_to_address_100us(int value);
int xg_signed_address(SS_XGDSPProgram *p, int index);
void xg_advance_fade(SS_XGDSPProgram *p, int sample_count, float target);

void xg_density_allpasses(SS_XGDSPProgram *p, int density, int diffusion, int row,
                          int doubled, const uint8_t *coefficient_list,
                          const uint8_t *address_list);
void xg_equalize_stereo(SS_XGDSPProgram *p, const float *input_left, const float *input_right,
                        float *output_left, float *output_right, int sample_count,
                        double gain, const uint8_t *list, double *state);

/* Filter designer. */
void xg_design_first_order(SS_XGDSPProgram *p, XGFilterShape shape, int frequency,
                           int gain_index, const uint8_t *list, int offset);
void xg_design_second_order(SS_XGDSPProgram *p, XGFilterShape shape, int frequency,
                            int gain_index, int width, const uint8_t *list);

#ifdef __cplusplus
}
#endif

#endif /* SS_XG_DSP_PROGRAM_H */