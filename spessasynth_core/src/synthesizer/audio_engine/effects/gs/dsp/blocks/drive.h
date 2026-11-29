/*
 * drive.h
 * The drive: DC blocker, three first order pre filters, a gain, a soft
 * clipper (oversampled below 32 kHz), a first order post filter, a peaking
 * dip, optional bass biquads, and a level compensation by drive. A preset
 * names the fixed design and gains; call set_preset, then set_drive. input
 * holds this sample after the DC blocker, for paths around a switched-off
 * drive. Port of upstream
 * effects/gs/implementation/dsp/blocks/drive.ts.
 */
#ifndef SS_GS_BLOCKS_DRIVE_H
#define SS_GS_BLOCKS_DRIVE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "first_order_filter.h"
#include "biquad.h"
#include "oversampler.h"

typedef struct {
	double gain;                /* in front of the clipper, per drive step */
	const uint8_t *postGain;    /* level compensation over 128, by drive */
	int postGainLength;
	double postFilterGain;      /* fixed gain of the post filters */
	void (*design)(SS_GSFirstOrder *pre1, SS_GSFirstOrder *pre2,
	               SS_GSFirstOrder *pre3, SS_GSFirstOrder *post,
	               SS_EFXBiquad *peak);
	void (*designBass)(SS_EFXBiquad *pre, SS_EFXBiquad *post); /* NULL: off */
} SS_EFXDrivePreset;

typedef struct {
	SS_GSFirstOrder dcBlocker, pre1, pre2, pre3, post;
	SS_EFXBiquad peak, bassPre, bassPost;
	SS_EFXOversampler *oversampler; /* only below the hardware rate */
	const SS_EFXDrivePreset *preset;
	double input, gain, postGain;
	bool bass;
} SS_EFXDrive;

extern const SS_EFXDrivePreset SS_EFX_DRIVE_GUITAR_OVERDRIVE;
extern const SS_EFXDrivePreset SS_EFX_DRIVE_GUITAR_DISTORTION;
extern const SS_EFXDrivePreset SS_EFX_DRIVE_GUITAR_DISTORTION_HP;
extern const SS_EFXDrivePreset SS_EFX_DRIVE_HUMANIZER;
extern const SS_EFXDrivePreset SS_EFX_DRIVE_ROTARY_MULTI;
extern const SS_EFXDrivePreset SS_EFX_DRIVE_BASS_OVERDRIVE;
extern const SS_EFXDrivePreset SS_EFX_DRIVE_BASS_DISTORTION;

void ss_efx_drive_init(SS_EFXDrive *d, double sr);
void ss_efx_drive_free(SS_EFXDrive *d);
void ss_efx_drive_set_preset(SS_EFXDrive *d, const SS_EFXDrivePreset *preset);
void ss_efx_drive_set_drive(SS_EFXDrive *d, int drive); /* 0 counts as 1 */
double ss_efx_drive_process(SS_EFXDrive *d, double x);
void ss_efx_drive_clear(SS_EFXDrive *d);

#endif /* SS_GS_BLOCKS_DRIVE_H */
