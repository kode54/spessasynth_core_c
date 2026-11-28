/*
 * efx_dsp.h
 * Shared DSP for the GS insertion (EFX) types: a bilinear biquad, the shared
 * gain laws (level/pan/balance/stage), and the Sound Canvas peaking bands.
 * Port of upstream effects/gs/implementation/dsp/{glue,peaking_table}.ts and
 * blocks/{biquad,peaking_band}.ts.
 */
#ifndef SS_EFX_DSP_H
#define SS_EFX_DSP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../gs_dsp.h"

/* The shared output stage: three 127/128 gains. */
#define SS_EFX_STAGE_GAIN ((127.0 / 128.0) * (127.0 / 128.0) * (127.0 / 128.0))
#define SS_EFX_STAGE_INPUT (127.0 / 256.0)
#define SS_EFX_STAGE_OUTPUT (SS_EFX_STAGE_GAIN / SS_EFX_STAGE_INPUT)
#define SS_EFX_MONO_INPUT (SS_EFX_STAGE_INPUT * 127.0 / 128.0)

double ss_efx_pan_left(int pan);   /* PAN_TABLE[pan] / 128 */
double ss_efx_pan_right(int pan);  /* PAN_TABLE[127 - pan] / 128 */

/* A fixed delay of whole 32 kHz samples; a Thiran allpass gives the fraction
 * at rates that are not a multiple of 32 kHz. */
typedef struct {
	SS_GSDelay line;
	bool use_line;
	int whole, order;
	double *a, *inputs, *outputs;
} SS_EFXOutputLag;

void ss_efx_lag_init(SS_EFXOutputLag *l, double sr, int samples);
void ss_efx_lag_free(SS_EFXOutputLag *l);
double ss_efx_lag_process(SS_EFXOutputLag *l, double x);
void ss_efx_lag_clear(SS_EFXOutputLag *l);

/* The mono input: 0.5 L + 0.5 R, the left one 32 kHz sample late. */
typedef struct {
	SS_EFXOutputLag left;
	double skewed_left, skewed_right;
} SS_EFXMonoMix;

void ss_efx_mono_mix_init(SS_EFXMonoMix *m, double sr);
void ss_efx_mono_mix_free(SS_EFXMonoMix *m);
double ss_efx_mono_mix_process(SS_EFXMonoMix *m, double left, double right);
void ss_efx_mono_mix_clear(SS_EFXMonoMix *m);

/* The panned mono output: the right one 32 kHz sample after the left. */
typedef struct {
	SS_EFXOutputLag lag;
	double left, right, gain_l, gain_r;
} SS_EFXMonoPan;

void ss_efx_mono_pan_init(SS_EFXMonoPan *p, double sr);
void ss_efx_mono_pan_free(SS_EFXMonoPan *p);
void ss_efx_mono_pan_set(SS_EFXMonoPan *p, int pan, double gain);
void ss_efx_mono_pan_process(SS_EFXMonoPan *p, double x);
void ss_efx_mono_pan_clear(SS_EFXMonoPan *p);

/* A second order section, bilinear, transposed direct form II. */
typedef struct {
	double b0, b1, b2, a1, a2, s1, s2, sr;
} SS_EFXBiquad;

void ss_efx_biquad_init(SS_EFXBiquad *b, double sr);
void ss_efx_biquad_off(SS_EFXBiquad *b);
void ss_efx_biquad_peaking(SS_EFXBiquad *b, double freq, double q, double gainDb);
void ss_efx_biquad_pole_zero(SS_EFXBiquad *b, double pole, double poleQ, double zero, double zeroQ);
void ss_efx_biquad_analog(SS_EFXBiquad *b, double n2, double n1, double n0, double d2, double d1, double d0);
double ss_efx_biquad_process(SS_EFXBiquad *b, double x);
void ss_efx_biquad_clear(SS_EFXBiquad *b);

/* A constant-Q peaking band of the hardware EQs. */
typedef struct { SS_EFXBiquad biquad; } SS_EFXPeaking;

void ss_efx_peaking_init(SS_EFXPeaking *p, double sr);
void ss_efx_peaking_set(SS_EFXPeaking *p, double freq, double lowerEdge, double gainDb);
void ss_efx_peaking_entry(SS_EFXPeaking *p, int table, int q, int gain);
void ss_efx_peaking_parameters(SS_EFXPeaking *p, int frequency, int q, int gain);
double ss_efx_peaking_process(SS_EFXPeaking *p, double x);
void ss_efx_peaking_clear(SS_EFXPeaking *p);

/* The shared gain laws. */
double ss_efx_level_gain(int level);     /* LEVEL_TABLE[level] / 128 */
double ss_efx_shelf_gain(int value);     /* clamp(value - 64, -12, 12) dB */
int ss_efx_peaking_gain(int value);      /* clamp(value - 0x34, 0, 24) */

/* The SC-88Pro conversion table columns. */
enum {
	SS_EFX_COL_PRE_DLY = 0, SS_EFX_COL_DLY1, SS_EFX_COL_DLY2, SS_EFX_COL_DLY3,
	SS_EFX_COL_DLY4, SS_EFX_COL_RATE1, SS_EFX_COL_RATE2, SS_EFX_COL_HF,
	SS_EFX_COL_CUT, SS_EFX_COL_EQ, SS_EFX_COL_LPF, SS_EFX_COL_MAN,
	SS_EFX_COL_AZIM, SS_EFX_COL_ACCL
};
double ss_efx_conversion(int value, int column);
double ss_efx_lfo_rate(double hz);       /* quantize to the hardware phase step */
double ss_efx_rate1(int value);          /* Rate1 column, 0.05-10 Hz */
double ss_efx_rate2(int value);          /* Rate2 column, 0.05-6.4 Hz */
double ss_efx_modulation_depth(int value); /* chorus swing in ms */
double ss_efx_resonance_gain(int value); /* RESONANCES[value] / 128 */

/* The phaser: per channel input + resonance feedback, a DC blocker and eight
 * equal first-order all-pass sections; one LFO moves every pole. Call step
 * once per sample, then process(channel, x). */
#define SS_EFX_PHASER_SECTIONS 8
#define SS_EFX_PHASER_CHANNELS 2
typedef struct {
	SS_GSLfo lfo;
	double scale, feedback_fraction, coefficient;
	double manual, sweep, depth, resonance;
	int feedback_delay, history_length;
	SS_GSFirstOrder dc[SS_EFX_PHASER_CHANNELS];
	double states[SS_EFX_PHASER_CHANNELS * SS_EFX_PHASER_SECTIONS];
	double *history;
} SS_EFXPhaser;

void ss_efx_phaser_init(SS_EFXPhaser *p, double sr);
void ss_efx_phaser_free(SS_EFXPhaser *p);
void ss_efx_phaser_set_manual(SS_EFXPhaser *p, int value);
void ss_efx_phaser_set_rate(SS_EFXPhaser *p, double hz);
void ss_efx_phaser_set_depth(SS_EFXPhaser *p, double depth);
void ss_efx_phaser_set_resonance(SS_EFXPhaser *p, int value);
void ss_efx_phaser_step(SS_EFXPhaser *p);
double ss_efx_phaser_process(SS_EFXPhaser *p, int channel, double x);
void ss_efx_phaser_clear(SS_EFXPhaser *p);

/* Tremolo / auto pan: an LFO moving the gain of both channels, in phase
 * (tremolo) or against each other (auto pan). Call process once per sample,
 * then read left/right. */
typedef struct {
	double left, right;
	SS_GSLfo lfo;
	double smoothing;
	bool pan;
	int wave;
	double depth, rest, smoothed;
} SS_EFXTremolo;

void ss_efx_tremolo_init(SS_EFXTremolo *t, double sr);
void ss_efx_tremolo_set_pan(SS_EFXTremolo *t, bool pan);
void ss_efx_tremolo_set_wave(SS_EFXTremolo *t, int wave);
void ss_efx_tremolo_set_rate(SS_EFXTremolo *t, double hz);
void ss_efx_tremolo_set_depth(SS_EFXTremolo *t, double depth);
void ss_efx_tremolo_process(SS_EFXTremolo *t);
void ss_efx_tremolo_clear(SS_EFXTremolo *t);

/* The wah: a resonant low/band pass whose cutoff follows the Manual, a
 * triangle LFO and an envelope follower on the input. */
typedef struct {
	SS_EFXBiquad filter;
	SS_GSLfo lfo;
	SS_GSFirstOrder side1, side2;
	double scale, attack, attack_seed, release, smoothing;
	bool band_pass, up, envelope_on;
	double peak, peak_value, manual, sensitivity, depth;
	double envelope, coefficient, last_coefficient, last_damping;
} SS_EFXWah;

void ss_efx_wah_init(SS_EFXWah *w, double sr);
void ss_efx_wah_set_filter_type(SS_EFXWah *w, bool band_pass);
void ss_efx_wah_set_peak(SS_EFXWah *w, int value);
void ss_efx_wah_set_manual(SS_EFXWah *w, double manual);
void ss_efx_wah_set_sensitivity(SS_EFXWah *w, double sens);
void ss_efx_wah_set_rate(SS_EFXWah *w, double hz);
void ss_efx_wah_set_depth(SS_EFXWah *w, double depth);
void ss_efx_wah_set_polarity(SS_EFXWah *w, bool up);
void ss_efx_wah_set_envelope(SS_EFXWah *w, bool on);
double ss_efx_wah_process(SS_EFXWah *w, double x);
void ss_efx_wah_clear(SS_EFXWah *w);

/* Twice the rate around a nonlinear stage: up makes two samples at the
 * double rate, down takes two back, both through the same Kaiser-windowed
 * half-band sinc. */
#define SS_EFX_OS_TAPS 31
typedef struct {
	double taps[SS_EFX_OS_TAPS], input[SS_EFX_OS_TAPS], doubled[SS_EFX_OS_TAPS];
	double first, second;
} SS_EFXOversampler;

void ss_efx_oversampler_init(SS_EFXOversampler *o);
void ss_efx_oversampler_up(SS_EFXOversampler *o, double x);
double ss_efx_oversampler_down(SS_EFXOversampler *o, double first, double second);
void ss_efx_oversampler_clear(SS_EFXOversampler *o);

/* The amp simulators' resonant band pass: the hardware's 32 kHz Chamberlin
 * filter turned back into its analog prototype and designed again at the
 * host rate. Both read the biquad's sample rate. */
void ss_efx_svf_highpass(SS_EFXBiquad *b, double freq, double q);
void ss_efx_svf_lowpass(SS_EFXBiquad *b, double freq, double q);

/* The drive: DC blocker, three first order pre filters, a gain, a soft
 * clipper (oversampled below 32 kHz), a first order post filter, a peaking
 * dip, optional bass biquads, and a level compensation by drive. A preset
 * names the fixed design and gains; call set_preset, then set_drive. input
 * holds this sample after the DC blocker, for paths around a switched-off
 * drive. */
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

void ss_efx_drive_init(SS_EFXDrive *d, double sr);
void ss_efx_drive_free(SS_EFXDrive *d);
void ss_efx_drive_set_preset(SS_EFXDrive *d, const SS_EFXDrivePreset *preset);
void ss_efx_drive_set_drive(SS_EFXDrive *d, int drive); /* 0 counts as 1 */
double ss_efx_drive_process(SS_EFXDrive *d, double x);
void ss_efx_drive_clear(SS_EFXDrive *d);

/* The guitar amp simulator: a first order low shelf, a resonant high pass,
 * a cabinet biquad, a resonant low pass and (3 Stack only) a short cabinet
 * echo. The amp keeps running while switched off, so switching it on does
 * not click; the caller switches its output. */
typedef struct {
	SS_GSFirstOrder shelf;
	SS_EFXBiquad highPass, cabinet, lowPass;
	SS_GSDelay comb;
	double combDelay, gain, echo;
} SS_EFXAmpSim;

void ss_efx_amp_sim_init(SS_EFXAmpSim *a, double sr);
void ss_efx_amp_sim_free(SS_EFXAmpSim *a);
void ss_efx_amp_sim_set_type(SS_EFXAmpSim *a, int type); /* 0-3 */
double ss_efx_amp_sim_process(SS_EFXAmpSim *a, double x);
void ss_efx_amp_sim_clear(SS_EFXAmpSim *a);

#endif /* SS_EFX_DSP_H */