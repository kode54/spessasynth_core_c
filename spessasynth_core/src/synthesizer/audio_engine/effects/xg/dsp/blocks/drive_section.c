/*
 * drive_section.c
 * Port of upstream effects/xg/implementation/dsp/blocks/drive_section.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <stdlib.h>

#include "drive_section.h"

void ss_xg_drive_section_init(SS_XGDriveSection *d, double sampleRate) {
	ss_dsp_fo_init(&d->highPass, sampleRate);
	ss_dsp_fo_init(&d->lowPass, sampleRate);
	ss_dsp_fo_init(&d->shelf, sampleRate);
	ss_dsp_svf_init(&d->outputFilter, sampleRate);
	ss_dsp_svf_init(&d->mid, sampleRate);
	ss_xg_clip_stack_init(&d->stack, sampleRate);
	const double latency = d->stack.latency;
	ss_dsp_fixed_init(&d->dryLeft, true);
	ss_dsp_fixed_init(&d->dryRight, true);
	ss_dsp_fixed_set(&d->dryLeft, latency);
	ss_dsp_fixed_set(&d->dryRight, latency);
	d->has_delay = latency > 0;
	if(d->has_delay) {
		const unsigned n = (unsigned)ceil(latency) + 8;
		d->delayLeft = (SS_DSPDelay *)calloc(1, sizeof(SS_DSPDelay));
		d->delayRight = (SS_DSPDelay *)calloc(1, sizeof(SS_DSPDelay));
		ss_dsp_delay_init(d->delayLeft, n);
		ss_dsp_delay_init(d->delayRight, n);
	} else {
		d->delayLeft = NULL; d->delayRight = NULL;
	}
	d->detector = 0; d->left = 0; d->right = 0;
}
void ss_xg_drive_section_free(SS_XGDriveSection *d) {
	if(d->delayLeft) { ss_dsp_delay_free(d->delayLeft); free(d->delayLeft); d->delayLeft = NULL; }
	if(d->delayRight) { ss_dsp_delay_free(d->delayRight); free(d->delayRight); d->delayRight = NULL; }
}
void ss_xg_drive_section_set_drive(SS_XGDriveSection *d, double gain, double edge) {
	ss_xg_clip_stack_set(&d->stack, gain, edge);
}
void ss_xg_drive_section_set_voicing(SS_XGDriveSection *d, const SS_XGDriveVoicing *v, double lowPass) {
	if(v->inputHighPass > 0) ss_dsp_fo_highpass(&d->highPass, v->inputHighPass, 1);
	else ss_dsp_fo_off(&d->highPass);
	if(v->inputLowPass > 0) ss_dsp_fo_lowpass(&d->lowPass, v->inputLowPass, 1);
	else ss_dsp_fo_off(&d->lowPass);
	const double w = ss_dsp_svf_prewarp(&d->outputFilter, lowPass);
	ss_dsp_svf_analog(&d->outputFilter, 0, 0, v->outputGain * w * w, 1, w / v->outputQ, w * w);
}
double ss_xg_drive_section_process(SS_XGDriveSection *d, double left, double right) {
	const double x = ss_dsp_fo_process(&d->highPass, 0.5 * (left + right));
	d->detector = x;
	const double y = ss_dsp_svf_process(&d->mid,
		ss_dsp_fo_process(&d->shelf,
			ss_dsp_svf_process(&d->outputFilter,
				ss_xg_clip_stack_process(&d->stack, ss_dsp_fo_process(&d->lowPass, x)))));
	if(d->has_delay) {
		ss_dsp_delay_write(d->delayLeft, (float)left);
		ss_dsp_delay_write(d->delayRight, (float)right);
		d->left = ss_dsp_fixed_read(&d->dryLeft, d->delayLeft);
		d->right = ss_dsp_fixed_read(&d->dryRight, d->delayRight);
	} else {
		d->left = left; d->right = right;
	}
	return y;
}
void ss_xg_drive_section_clear(SS_XGDriveSection *d) {
	ss_dsp_fo_clear(&d->highPass);
	ss_dsp_fo_clear(&d->lowPass);
	ss_dsp_fo_clear(&d->shelf);
	ss_dsp_svf_clear(&d->outputFilter);
	ss_dsp_svf_clear(&d->mid);
	ss_xg_clip_stack_clear(&d->stack);
	if(d->has_delay) {
		ss_dsp_delay_clear(d->delayLeft);
		ss_dsp_delay_clear(d->delayRight);
	}
	d->detector = 0; d->left = 0; d->right = 0;
}
