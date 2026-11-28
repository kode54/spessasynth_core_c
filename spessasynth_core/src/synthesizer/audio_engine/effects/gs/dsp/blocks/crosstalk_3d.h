/*
 * crosstalk_3d.h
 * The 3D stage of 3D Chorus and 3D Delay: two sources placed at left and right
 * 90 degrees through the fixed near and far ear pair, then the output mode.
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/crosstalk_3d.ts.
 */
#ifndef SS_GS_BLOCKS_CROSSTALK_3D_H
#define SS_GS_BLOCKS_CROSSTALK_3D_H

#include <stdbool.h>

#include "hrtf_pair.h"
#include "output_mode_3d.h"

typedef struct {
	double left, right;
	SS_GS_HRTFPair first, second;
	SS_GS_OutputMode3D output;
} SS_GS_Crosstalk3D;

void ss_gs_crosstalk_3d_init(SS_GS_Crosstalk3D *c, double sample_rate);
void ss_gs_crosstalk_3d_free(SS_GS_Crosstalk3D *c);
void ss_gs_crosstalk_3d_set_phones(SS_GS_Crosstalk3D *c, bool phones);
void ss_gs_crosstalk_3d_process(SS_GS_Crosstalk3D *c, double a, double b);
void ss_gs_crosstalk_3d_clear(SS_GS_Crosstalk3D *c);

#endif /* SS_GS_BLOCKS_CROSSTALK_3D_H */
