/*
 * stereo_output.h
 * The output of most stereo types: dry and wet mixed by the balance, then the
 * 2-band EQ (200 Hz and 4 kHz shelves) per side and the output gain.  Port of
 * upstream effects/gs/implementation/dsp/blocks/stereo_output.ts.
 */
#ifndef SS_GS_BLOCKS_STEREO_OUTPUT_H
#define SS_GS_BLOCKS_STEREO_OUTPUT_H

#include "shelf_eq.h"

typedef struct {
	double left, right;
	SS_EFXShelfEQ shelves_l, shelves_r;
	double dry, wet, gain;
} SS_GSStereoOutput;

void ss_gs_stereo_output_init(SS_GSStereoOutput *o, double sample_rate);
/** balance: 0 dry, 127 wet; low/high are the shelf gain parameters. */
void ss_gs_stereo_output_set(SS_GSStereoOutput *o, int balance, int low, int high,
                             double gain);
void ss_gs_stereo_output_process(SS_GSStereoOutput *o, double dry_l, double wet_l,
                                 double dry_r, double wet_r);
void ss_gs_stereo_output_clear(SS_GSStereoOutput *o);

#endif /* SS_GS_BLOCKS_STEREO_OUTPUT_H */
