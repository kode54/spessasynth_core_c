/*
 * multi_effect.h
 * The shared parts of the nine GS multis: the MonoMix input with its late
 * right output (the GSMulti base), and the compressor, drive, phaser, EQ,
 * chorus/flanger and delay blocks they reuse.
 * The concrete types live in rotary_multi.c, guitar_multis.c,
 * clean_guitar_multi.c, bass_multi.c, rhodes_multi.c and keyboard_multi.c.
 * Port of upstream
 * effects/gs/implementation/dsp/effects/guitar_multi.ts.
 */
#ifndef SS_GS_EFFECTS_MULTI_EFFECT_H
#define SS_GS_EFFECTS_MULTI_EFFECT_H

#include "../insertion_internal.h"
#include "../blocks/amp_simulator.h"
#include "../blocks/bass_amp_simulator.h"
#include "../blocks/drive.h"
#include "../blocks/dynamics.h"
#include "../blocks/lfo.h"
#include "../blocks/modulated_delay.h"
#include "../blocks/mono_mix.h"
#include "../blocks/output_lag.h"
#include "../blocks/peaking_band.h"
#include "../blocks/phaser.h"
#include "../blocks/shelf_eq.h"
#include "../blocks/delay.h"

/* The multis on the mono mix write their right output one 32 kHz sample
 * after the left one. */
typedef struct {
	SS_InsertionProcessor base;
	/** The type's 20 default parameters, applied by reset. */
	const uint8_t *defaults;
	uint8_t parameters[20];
	/** The largest valid value of each parameter (127 unless the type limits it). */
	uint8_t param_max[20];
	/** The smallest valid value of each parameter (0 unless the type sets it). */
	uint8_t param_min[20];
	int8_t control[2];
	/** The output level, set by the type's update. */
	double gain;
	SS_EFXMonoMix mix;
	SS_EFXOutputLag lag;
} SS_GSMultiFX;

/** Wires nothing but the mix and the lag; the caller sets the type table and
 *  its blocks.  Then the caller's type fills defaults/limits and calls reset. */
void ss_efx_multi_init(SS_GSMultiFX *e, uint32_t type, uint32_t sample_rate,
	const uint8_t *defaults);
/** Writes one output sample, the right one late. */
void ss_efx_multi_output(SS_GSMultiFX *e, double left, double right,
	float *outputLeft, float *outputRight, int i);
/** The shared vtable set_parameter: a value outside the type's range is
 *  ignored, otherwise the parameter lands and the caller updates.  @return
 *  whether the write was accepted. */
bool ss_efx_multi_set_param(SS_GSMultiFX *e, int parameter, int value);
/** The shared vtable set_control. */
void ss_efx_multi_set_control(SS_GSMultiFX *e, int offset1, int offset2);
/** The shared vtable free for the mix and the lag (the type frees its own
 *  blocks first). */
void ss_efx_multi_free(SS_GSMultiFX *e);
/** A parameter with an EFX control source's offset added, clamped 0-127. */
int ss_efx_multi_controlled(const SS_GSMultiFX *e, int source, int parameter);

/* The gain after the wah of the multis. */
#define SS_EFX_MULTI_WAH_GAIN ((127.0 / 32.0) * (127.0 / 128.0))

/* The compressor of the multis (parameters 1-4: sustain, attack, level and
 * switch, the manuals swap the first two names): the Compressor's dynamics
 * with its post gain at +6 dB and a level after it. The compressor runs when
 * it is switched off too. */
typedef struct {
	SS_EFXCompressor dynamics;
	bool on;
} SS_EFXMultiCompressor;

void ss_efx_multi_compressor_init(SS_EFXMultiCompressor *c, double sr,
	double lookaheadSeconds);
/** @param parameters The type's parameters (0-3 are the compressor's). */
void ss_efx_multi_compressor_update(SS_EFXMultiCompressor *c,
	const uint8_t *parameters);
double ss_efx_multi_compressor_process(SS_EFXMultiCompressor *c, double x);
void ss_efx_multi_compressor_clear(SS_EFXMultiCompressor *c);

/* The drive section of the guitar and bass multis: overdrive or distortion,
 * in some of them the 2-band EQ, then the amp simulator (switchable). The
 * drive switch bypasses the whole section, the path around it goes through
 * the drive's DC blocker. */
typedef struct {
	SS_EFXDrive drive;
	/* The gain of the path around the drive, on the drive's DC blocked input. */
	double bypassGain;
	SS_EFXAmpSim amp;
	SS_EFXBassAmpSim bassAmp;
	bool hasBassAmp;
	SS_EFXShelfEQ shelves;
	bool hasShelves;
	const SS_EFXDrivePreset *overdrive, *distortion, *preset;
	bool driveOn, ampOn;
} SS_EFXMultiDrive;

/** @param bypassGain The gain of the path around the section when the drive
 *  is off, 1 if none; shelves adds the 2-band EQ between the drive and the
 *  amp; bassAmp swaps the amp simulator for the bass one. */
void ss_efx_multi_drive_init(SS_EFXMultiDrive *d, double sr,
	const SS_EFXDrivePreset *overdrive, const SS_EFXDrivePreset *distortion,
	double bypassGain, bool shelves, bool bassAmp);
/** @param distortion The distortion instead of the overdrive.
 *  The filters are only redesigned when the drive type changes. */
void ss_efx_multi_drive_update(SS_EFXMultiDrive *d, bool distortion,
	int drive, int ampType, bool ampOn, bool driveOn);
void ss_efx_multi_drive_set_shelves(SS_EFXMultiDrive *d, int low, int high);
double ss_efx_multi_drive_process(SS_EFXMultiDrive *d, double x);
void ss_efx_multi_drive_clear(SS_EFXMultiDrive *d);
void ss_efx_multi_drive_free(SS_EFXMultiDrive *d);

/* The phaser of the keyboard multis: the mono sum of both channels into the
 * phaser, its output added to each channel at the mix level. Rate on the
 * Rate2 column. */
typedef struct {
	double left, right;
	SS_EFXPhaser phaser;
	double wet;
} SS_EFXMultiPhaser;

void ss_efx_multi_phaser_init(SS_EFXMultiPhaser *p, double sr);
/** @param rate The rate parameter (Rate2 column). */
void ss_efx_multi_phaser_update(SS_EFXMultiPhaser *p, int manual, int rate,
	int depth, int resonance, int mix);
void ss_efx_multi_phaser_process(SS_EFXMultiPhaser *p, double left, double right);
void ss_efx_multi_phaser_clear(SS_EFXMultiPhaser *p);
void ss_efx_multi_phaser_free(SS_EFXMultiPhaser *p);

/* The 3-band EQ of the multis: the low and high shelves (200 Hz and 4 kHz)
 * and a peaking band. */
typedef struct {
	/* The peaking band, for Keyboard Multi's right band after a type select. */
	SS_EFXPeaking mid;
	SS_EFXShelfEQ shelves;
} SS_EFXMultiEQ;

void ss_efx_multi_eq_init(SS_EFXMultiEQ *q, double sr);
void ss_efx_multi_eq_set_shelves(SS_EFXMultiEQ *q, int low, int high);
/** @param frequency The mid frequency (EQ column, one table every 8 values),
 *  q the Q index (0-4), gain the gain parameter (0x34-0x4c is -12 to +12 dB). */
void ss_efx_multi_eq_set_mid(SS_EFXMultiEQ *q, int frequency, int qIndex, int gain);
double ss_efx_multi_eq_process(SS_EFXMultiEQ *q, double x);
void ss_efx_multi_eq_clear(SS_EFXMultiEQ *q);

/* The chorus or flanger of the multis: the mono chain into a line with two
 * reads, the left one also feeds back (flanger). Each output is the chain
 * plus its read at the wet level. Pre delay 0.5 ms, rate on the Rate2
 * column. The chorus reads are half a cycle apart, the flanger's together. */
typedef struct {
	double left, right;
	SS_GSLfo lfo;
	SS_GSModulatedDelay delay;
	double wet;
} SS_EFXMultiModulation;

void ss_efx_multi_modulation_init(SS_EFXMultiModulation *m, double sr);
/** @param feedback The flanger feedback parameter. */
void ss_efx_multi_modulation_update(SS_EFXMultiModulation *m, bool flanger,
	int rate, int depth, int feedback, int wet);
/** Puts a high pass in the line (in the loop, like the tone filters of the
 *  choruses). */
void ss_efx_multi_modulation_set_high_pass(SS_EFXMultiModulation *m,
	double frequency, double gain);
void ss_efx_multi_modulation_process(SS_EFXMultiModulation *m, double x);
void ss_efx_multi_modulation_clear(SS_EFXMultiModulation *m);
void ss_efx_multi_modulation_free(SS_EFXMultiModulation *m);

/* The delay of the multis: the mean of both channels plus the feedback into
 * one line, its echo added to each channel at the wet level. Time on the
 * Dly4 column, feedback on the resonance table, optional HF damp. */
typedef struct {
	double left, right;
	SS_GSTapDelay delay;
	double feedback, wet;
} SS_EFXMultiDelay;

void ss_efx_multi_delay_init(SS_EFXMultiDelay *d, double sr);
/** @param damp The HF damp parameter (HF column), 127 if missing. */
void ss_efx_multi_delay_update(SS_EFXMultiDelay *d, int time, int feedback,
	int wet, int damp);
void ss_efx_multi_delay_process(SS_EFXMultiDelay *d, double left, double right);
void ss_efx_multi_delay_clear(SS_EFXMultiDelay *d);
void ss_efx_multi_delay_free(SS_EFXMultiDelay *d);

#endif /* SS_GS_EFFECTS_MULTI_EFFECT_H */
