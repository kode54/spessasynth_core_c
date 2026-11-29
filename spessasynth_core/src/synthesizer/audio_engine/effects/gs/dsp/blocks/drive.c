/*
 * drive.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/drive.ts.
 */
#include <math.h>
#include <stdlib.h>

#include "drive.h"
#include "../hardware.h"

/* The level compensation of the guitar drives (DRIVE_B). */
static const uint8_t GUITAR_POST_GAIN[7] = { 58, 58, 29, 21, 17, 15, 14 };
static const uint8_t HUMANIZER_POST_GAIN[11] = { 77, 77, 38, 25, 19, 16, 14, 13, 12, 11, 10 };

static void design_guitar_overdrive(SS_GSFirstOrder *pre1, SS_GSFirstOrder *pre2,
                                    SS_GSFirstOrder *pre3, SS_GSFirstOrder *post,
                                    SS_EFXBiquad *peak) {
	ss_gs_fo_highpass(pre1, 328.5);
	ss_gs_fo_highpass(pre2, 202.9);
	ss_gs_fo_lowpass(pre3, 2368, 1);
	ss_gs_fo_high_shelf(post, 1002, -10.08);
	ss_efx_biquad_off(peak);
}
const SS_EFXDrivePreset SS_EFX_DRIVE_GUITAR_OVERDRIVE = {
	8 * 0.99602 * 0.97959, GUITAR_POST_GAIN, 7, 127.0 / 128.0,
	design_guitar_overdrive, NULL
};

static void design_guitar_distortion(SS_GSFirstOrder *pre1, SS_GSFirstOrder *pre2,
                                     SS_GSFirstOrder *pre3, SS_GSFirstOrder *post,
                                     SS_EFXBiquad *peak) {
	/* The zero sits in the right half plane: the lows come back inverted. */
	ss_gs_fo_pole_zero(pre1, -84.12, 678.1, 1.0083);
	ss_gs_fo_off(pre2);
	ss_gs_fo_lowpass(pre3, 1548, 1);
	ss_gs_fo_high_shelf(post, 202.9, -6.06);
	ss_efx_biquad_peaking(peak, 1063.9, 0.53, -6.02);
}
const SS_EFXDrivePreset SS_EFX_DRIVE_GUITAR_DISTORTION = {
	(32 * 127) / 128.0, GUITAR_POST_GAIN, 7, 1,
	design_guitar_distortion, NULL
};

/* The Distortion of the combinations and multis: a plain 678.1 Hz high pass
 * in front instead of the low cut, and its own level compensation. */
static void design_guitar_distortion_hp(SS_GSFirstOrder *pre1, SS_GSFirstOrder *pre2,
                                        SS_GSFirstOrder *pre3, SS_GSFirstOrder *post,
                                        SS_EFXBiquad *peak) {
	design_guitar_distortion(pre1, pre2, pre3, post, peak);
	ss_gs_fo_highpass(pre1, 678.1);
}
static const uint8_t DISTORTION_HP_POST_GAIN[6] = { 35, 35, 22, 19, 18, 17 };
const SS_EFXDrivePreset SS_EFX_DRIVE_GUITAR_DISTORTION_HP = {
	(32 * 127) / 128.0, DISTORTION_HP_POST_GAIN, 6, 1,
	design_guitar_distortion_hp, NULL
};

static void design_no_filters(SS_GSFirstOrder *pre1, SS_GSFirstOrder *pre2,
                              SS_GSFirstOrder *pre3, SS_GSFirstOrder *post,
                              SS_EFXBiquad *peak) {
	ss_gs_fo_off(pre1); ss_gs_fo_off(pre2); ss_gs_fo_off(pre3);
	ss_gs_fo_off(post);
	ss_efx_biquad_off(peak);
}
const SS_EFXDrivePreset SS_EFX_DRIVE_HUMANIZER = {
	2, HUMANIZER_POST_GAIN, 11, 127.0 / 128.0, design_no_filters, NULL
};
const SS_EFXDrivePreset SS_EFX_DRIVE_ROTARY_MULTI = {
	2, HUMANIZER_POST_GAIN, 11, 0.5, design_no_filters, NULL
};

/* The level compensation of the bass drives (BASS_DRIVE_B), and their shared
 * post filter scale. */
static const uint8_t BASS_OD_POST_GAIN[8] = { 79, 79, 41, 30, 25, 22, 21, 20 };
static const uint8_t BASS_DS_POST_GAIN[5] = { 16, 16, 10, 9, 8 };
#define BASS_POST_FILTER_GAIN ((4.0 * 127.0 / 128.0) * 0.125)

static void design_bass_overdrive(SS_GSFirstOrder *pre1, SS_GSFirstOrder *pre2,
                                  SS_GSFirstOrder *pre3, SS_GSFirstOrder *post,
                                  SS_EFXBiquad *peak) {
	ss_gs_fo_highpass_gain(pre1, 370.98, 1.00405);
	ss_gs_fo_off(pre2);
	ss_gs_fo_off(pre3);
	ss_gs_fo_pole_zero(post, 3519.8, 370.98, 0.101215);
	ss_efx_biquad_off(peak);
}
const SS_EFXDrivePreset SS_EFX_DRIVE_BASS_OVERDRIVE = {
	(8.0 * 127.0) / 128.0, BASS_OD_POST_GAIN, 8, BASS_POST_FILTER_GAIN,
	design_bass_overdrive, NULL
};

static void design_bass_distortion(SS_GSFirstOrder *pre1, SS_GSFirstOrder *pre2,
                                   SS_GSFirstOrder *pre3, SS_GSFirstOrder *post,
                                   SS_EFXBiquad *peak) {
	ss_gs_fo_highpass_gain(pre1, 588.61, 0.991736);
	ss_gs_fo_off(pre2);
	ss_gs_fo_off(pre3);
	ss_gs_fo_pole_zero(post, 1968.04, 3866.21, 2.01093);
	ss_efx_biquad_peaking(peak, 1417.1, 1.19024, -6.0206);
}
/* The Distortion's low boost: a second order low pass under a wide low pass
 * that is 3 (+9.5 dB) at DC and unity at Nyquist. */
static void design_bass_distortion_bass(SS_EFXBiquad *pre, SS_EFXBiquad *post) {
	const double w = ss_gs_fo_prewarp(2109.7, pre->sr);
	ss_efx_biquad_analog(pre, 0, 0, 0.941176 * w * w, 1, w / 0.735465, w * w);
	const double wp = ss_gs_fo_prewarp(28.1846, post->sr);
	const double wz = ss_gs_fo_prewarp(48.8166, post->sr);
	ss_efx_biquad_analog(post, 1, wz / 0.135549, wz * wz, 1, wp / 0.782248, wp * wp);
}
const SS_EFXDrivePreset SS_EFX_DRIVE_BASS_DISTORTION = {
	32, BASS_DS_POST_GAIN, 5, BASS_POST_FILTER_GAIN,
	design_bass_distortion, design_bass_distortion_bass
};

void ss_efx_drive_init(SS_EFXDrive *d, double sr) {
	ss_gs_fo_init(&d->dcBlocker, sr);
	ss_gs_fo_highpass(&d->dcBlocker, SS_GS_DC_BLOCKER_HZ);
	ss_gs_fo_init(&d->pre1, sr);
	ss_gs_fo_init(&d->pre2, sr);
	ss_gs_fo_init(&d->pre3, sr);
	ss_gs_fo_init(&d->post, sr);
	ss_efx_biquad_init(&d->peak, sr);
	ss_efx_biquad_init(&d->bassPre, sr);
	ss_efx_biquad_init(&d->bassPost, sr);
	d->oversampler = sr < SS_GS_HARDWARE_RATE
		? (SS_EFXOversampler *)malloc(sizeof(SS_EFXOversampler)) : NULL;
	if(d->oversampler) ss_efx_oversampler_init(d->oversampler);
	d->preset = &SS_EFX_DRIVE_GUITAR_OVERDRIVE;
	d->bass = false;
	d->input = 0; d->gain = 0; d->postGain = 0;
}
void ss_efx_drive_free(SS_EFXDrive *d) {
	free(d->oversampler);
	d->oversampler = NULL;
}
void ss_efx_drive_set_preset(SS_EFXDrive *d, const SS_EFXDrivePreset *preset) {
	d->preset = preset;
	preset->design(&d->pre1, &d->pre2, &d->pre3, &d->post, &d->peak);
	d->bass = preset->designBass != NULL;
	if(preset->designBass) preset->designBass(&d->bassPre, &d->bassPost);
	else {
		ss_efx_biquad_off(&d->bassPre);
		ss_efx_biquad_off(&d->bassPost);
	}
}
void ss_efx_drive_set_drive(SS_EFXDrive *d, int drive) {
	const SS_EFXDrivePreset *p = d->preset;
	const int dn = drive < 1 ? 1 : drive;
	d->gain = p->gain * dn;
	const int index = dn < p->postGainLength ? dn : p->postGainLength - 1;
	d->postGain = (p->postGain[index] / 128.0) * p->postFilterGain;
}

/* The hard clip and the waveshaper: linear (x 0.875) below a quarter of
 * full scale, then a quadratic saturation flattening out at full scale. */
static double drive_shape(double x) {
	const double c = fmax(-1, fmin(1, x));
	return c * (0.875 - 0.5 * fmax(0, 0.9921875 * fabs(c) - 0.25));
}

double ss_efx_drive_process(SS_EFXDrive *d, double x) {
	const double blocked = ss_gs_fo_process(&d->dcBlocker, (float)x);
	d->input = blocked;
	double y = ss_gs_fo_process(&d->pre1, (float)blocked);
	y = ss_gs_fo_process(&d->pre2, (float)y);
	y = ss_gs_fo_process(&d->pre3, (float)y);
	if(d->bass) y = ss_efx_biquad_process(&d->bassPre, y);
	y *= d->gain;
	if(d->oversampler) {
		ss_efx_oversampler_up(d->oversampler, y);
		y = ss_efx_oversampler_down(d->oversampler,
			drive_shape(d->oversampler->first),
			drive_shape(d->oversampler->second));
	} else {
		y = drive_shape(y);
	}
	y = ss_efx_biquad_process(&d->peak, (double)ss_gs_fo_process(&d->post, (float)y));
	if(d->bass) y = ss_efx_biquad_process(&d->bassPost, y);
	return d->postGain * y;
}
void ss_efx_drive_clear(SS_EFXDrive *d) {
	ss_gs_fo_clear(&d->dcBlocker);
	d->input = 0;
	ss_gs_fo_clear(&d->pre1); ss_gs_fo_clear(&d->pre2); ss_gs_fo_clear(&d->pre3);
	ss_gs_fo_clear(&d->post);
	ss_efx_biquad_clear(&d->peak);
	ss_efx_biquad_clear(&d->bassPre); ss_efx_biquad_clear(&d->bassPost);
	if(d->oversampler) ss_efx_oversampler_clear(d->oversampler);
}
