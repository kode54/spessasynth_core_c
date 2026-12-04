/*
 * drive_section.h
 * The MU2000 drive section shared by DISTORTION, OVER DRIVE, AMP SIMULATOR and the
 * auto wah's drive: input band -> clip stack -> output low pass -> shelf + mid EQ.
 * Below 44.1 kHz the stack lags, so left/right hold the input delayed to match.
 * Port of upstream effects/xg/implementation/dsp/blocks/drive_section.ts.
 */
#ifndef SS_XG_DSP_BLOCKS_DRIVE_SECTION_H
#define SS_XG_DSP_BLOCKS_DRIVE_SECTION_H

#include <stdbool.h>
#include "../../../dsp/first_order_filter.h"
#include "../../../dsp/svf_section.h"
#include "../../../dsp/delay_line.h"
#include "../../../dsp/fixed_read.h"
#include "clip_stack.h"

typedef struct {
	double inputHighPass, inputLowPass, outputQ, outputGain;
} SS_XGDriveVoicing;

typedef struct {
	SS_DSPFirstOrder highPass, lowPass, shelf;
	SS_DSPSVF outputFilter, mid;
	SS_XGClipStack stack;
	SS_DSPDelay *delayLeft, *delayRight;
	SS_DSPFixedRead dryLeft, dryRight;
	bool has_delay;
	double detector, left, right;
} SS_XGDriveSection;

void ss_xg_drive_section_init(SS_XGDriveSection *d, double sampleRate);
void ss_xg_drive_section_free(SS_XGDriveSection *d);
void ss_xg_drive_section_set_drive(SS_XGDriveSection *d, double gain, double edge);
void ss_xg_drive_section_set_voicing(SS_XGDriveSection *d, const SS_XGDriveVoicing *v, double lowPass);
double ss_xg_drive_section_process(SS_XGDriveSection *d, double left, double right);
void ss_xg_drive_section_clear(SS_XGDriveSection *d);

#endif /* SS_XG_DSP_BLOCKS_DRIVE_SECTION_H */
