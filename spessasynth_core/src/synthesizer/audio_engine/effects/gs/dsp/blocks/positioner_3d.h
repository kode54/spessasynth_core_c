/*
 * positioner_3d.h
 * A Manual azimuth change crossfades over 46 32 kHz samples (1.44 ms).
 * The 3D positioner of 3D Auto and 3D Manual: a mono source at an azimuth,
 * heard through the near and far ear of the direction.  Port of upstream
 * effects/gs/implementation/dsp/blocks/positioner_3d.ts.
 */
#ifndef SS_GS_BLOCKS_POSITIONER_3D_H
#define SS_GS_BLOCKS_POSITIONER_3D_H

#include <stdbool.h>

#include "hrtf_pair.h"

typedef struct {
	double left, right;
	SS_GS_HRTFPair pair;
	double sample_rate;
	double position, target, increment;
	bool turning, moving;
	SS_GS_HRTFSet from, to;
	double fade;
	double fade_step;
} SS_GS_Positioner3D;

void ss_gs_positioner_3d_init(SS_GS_Positioner3D *p, double sample_rate);
void ss_gs_positioner_3d_free(SS_GS_Positioner3D *p);
/** @p degrees The azimuth (the Azim column), negative on the left.
 *  @p jump Start there at once (a reset) instead of crossfading or turning there. */
void ss_gs_positioner_3d_set_azimuth(SS_GS_Positioner3D *p, double degrees, bool jump);
/** @p hz The turning speed in turns per second. @p clockwise Clockwise (the azimuth increasing). */
void ss_gs_positioner_3d_set_speed(SS_GS_Positioner3D *p, double hz, bool clockwise);
void ss_gs_positioner_3d_set_turning(SS_GS_Positioner3D *p, bool on);
void ss_gs_positioner_3d_process(SS_GS_Positioner3D *p, double x);
void ss_gs_positioner_3d_clear(SS_GS_Positioner3D *p);

#endif /* SS_GS_BLOCKS_POSITIONER_3D_H */
