/*
 * output_mode_3d.h
 * The 3D types' output: phones pass the two ear signals, speakers cancel the
 * crosstalk between the speakers.  Port of upstream
 * effects/gs/implementation/dsp/blocks/output_mode_3d.ts.
 */
#ifndef SS_GS_BLOCKS_OUTPUT_MODE_3D_H
#define SS_GS_BLOCKS_OUTPUT_MODE_3D_H

#include <stdbool.h>

#include "delay_line.h"

typedef struct {
	double left, right;
	SS_GSDelay ear1, ear2, shuffled1, shuffled2;
	double step;
	double numerator;
	double ramp_step;
	bool ramped;
	double gain, target;
} SS_GS_OutputMode3D;

void ss_gs_output_mode_3d_init(SS_GS_OutputMode3D *o, double sample_rate, double numerator, bool ramped);
void ss_gs_output_mode_3d_free(SS_GS_OutputMode3D *o);
void ss_gs_output_mode_3d_set_phones(SS_GS_OutputMode3D *o, bool phones);
void ss_gs_output_mode_3d_settle(SS_GS_OutputMode3D *o);
void ss_gs_output_mode_3d_process(SS_GS_OutputMode3D *o, double e1, double e2);
void ss_gs_output_mode_3d_clear(SS_GS_OutputMode3D *o);

#endif /* SS_GS_BLOCKS_OUTPUT_MODE_3D_H */
