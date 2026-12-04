/*
 * input_eq.h
 * The stereo input EQ of the delays, modulation types, phasers and auto wah, and
 * the whole 2-band EQ: per side a low shelf then a high shelf (plateau corners),
 * with an optional peaking mid band in front. Port of upstream
 * effects/xg/implementation/dsp/blocks/input_eq.ts.
 */
#ifndef SS_XG_DSP_BLOCKS_INPUT_EQ_H
#define SS_XG_DSP_BLOCKS_INPUT_EQ_H

#include <stdbool.h>
#include <stdint.h>
#include "../../../dsp/first_order_filter.h"
#include "../../../dsp/svf_section.h"

typedef struct {
	SS_DSPFirstOrder lowLeft, highLeft, lowRight, highRight;
	SS_DSPSVF midLeft, midRight;
	bool has_mid;
	int shelves, mid;   /* first shelf parameter; first mid parameter (-1 without) */
} SS_XGInputEQ;

void ss_xg_input_eq_init(SS_XGInputEQ *e, double sampleRate, int shelves, int mid);
void ss_xg_input_eq_set(SS_XGInputEQ *e, const int16_t *parameters);
double ss_xg_input_eq_process_left(SS_XGInputEQ *e, double x);
double ss_xg_input_eq_process_right(SS_XGInputEQ *e, double x);
void ss_xg_input_eq_clear(SS_XGInputEQ *e);

#endif /* SS_XG_DSP_BLOCKS_INPUT_EQ_H */
