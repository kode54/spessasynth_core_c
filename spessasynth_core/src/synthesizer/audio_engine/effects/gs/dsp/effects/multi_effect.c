/*
 * multi_effect.c
 * Port of upstream
 * effects/gs/implementation/dsp/effects/guitar_multi.ts.
 */
#include <string.h>

#include "multi_effect.h"
#include "../conversion.h"
#include "../glue.h"

/* The fixed pre delay of the multis' chorus and flanger, in ms (16 samples
 * at 32 kHz). */
#define MODULATION_PRE_DELAY 0.5
/* The dry gain of the chorus/flanger and delay stages, and the gain into
 * their lines and into the phaser. */
#define STAGE_DRY (127.0 / 128.0)
/* The multis' drives see their input 128/127 hotter than the drive types do
 * and give back 127/128 less after the clipper (the same linear gain, a
 * level 0.07 dB lower once they saturate). */
#define DRIVE_INPUT (128.0 / 127.0)
#define DRIVE_OUTPUT (127.0 / 128.0)

void ss_efx_multi_init(SS_GSMultiFX *e, uint32_t type, uint32_t sample_rate,
	const uint8_t *defaults) {
	e->base.type = type;
	e->defaults = defaults;
	for(int i = 0; i < 20; i++) {
		e->param_max[i] = 127;
		e->param_min[i] = 0;
	}
	e->gain = 0;
	e->control[0] = 0; e->control[1] = 0;
	const double sr = (double)sample_rate;
	ss_efx_mono_mix_init(&e->mix, sr);
	/* The right output comes one 32 kHz sample after the left one. */
	ss_efx_lag_init(&e->lag, sr, 1);
}
void ss_efx_multi_output(SS_GSMultiFX *e, double left, double right,
	float *outputLeft, float *outputRight, int i) {
	outputLeft[i] = (float)(left * e->gain);
	outputRight[i] = (float)ss_efx_lag_process(&e->lag, right * e->gain);
}
bool ss_efx_multi_set_param(SS_GSMultiFX *e, int parameter, int value) {
	if(parameter < 0 || parameter >= 20) return false;
	/* Like the hardware, a value outside the type's range is ignored. */
	if(value > e->param_max[parameter] || value < e->param_min[parameter]) return false;
	e->parameters[parameter] = (uint8_t)value;
	return true;
}
void ss_efx_multi_set_control(SS_GSMultiFX *e, int offset1, int offset2) {
	e->control[0] = (int8_t)offset1;
	e->control[1] = (int8_t)offset2;
}
void ss_efx_multi_free(SS_GSMultiFX *e) {
	ss_efx_mono_mix_free(&e->mix);
	ss_efx_lag_free(&e->lag);
}
int ss_efx_multi_controlled(const SS_GSMultiFX *e, int source, int parameter) {
	int v = (int)e->parameters[parameter] + (int)e->control[source];
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	return v;
}

void ss_efx_multi_compressor_init(SS_EFXMultiCompressor *c, double sr,
	double lookaheadSeconds) {
	ss_efx_compressor_init(&c->dynamics, sr, lookaheadSeconds);
	c->on = false;
}
void ss_efx_multi_compressor_update(SS_EFXMultiCompressor *c,
	const uint8_t *p) {
	SS_EFXCompressor *d = &c->dynamics;
	ss_efx_compressor_set_recovery_rate(d, ss_efx_recovery_rate(p[0]));
	ss_efx_compressor_set_makeup(d, ss_efx_detector_gain(p[1]));
	ss_efx_dynamics_set_post_gain(&d->base, 2 * ss_efx_level_gain(p[2]));
	c->on = p[3] == 1;
}
double ss_efx_multi_compressor_process(SS_EFXMultiCompressor *c, double x) {
	const double y = ss_efx_compressor_process(&c->dynamics, x);
	return c->on ? y : x;
}
void ss_efx_multi_compressor_clear(SS_EFXMultiCompressor *c) {
	ss_efx_compressor_clear(&c->dynamics);
}

void ss_efx_multi_drive_init(SS_EFXMultiDrive *d, double sr,
	const SS_EFXDrivePreset *overdrive, const SS_EFXDrivePreset *distortion,
	double bypassGain, bool shelves, bool bassAmp) {
	ss_efx_drive_init(&d->drive, sr);
	/* The drive's input is DRIVE_INPUT times the section's. */
	d->bypassGain = bypassGain / DRIVE_INPUT;
	ss_efx_amp_sim_init(&d->amp, sr);
	ss_efx_bass_amp_sim_init(&d->bassAmp, sr);
	d->hasBassAmp = bassAmp;
	ss_efx_shelf_eq_init(&d->shelves, sr);
	d->hasShelves = shelves;
	d->overdrive = overdrive;
	d->distortion = distortion;
	d->preset = NULL;
	d->driveOn = false; d->ampOn = false;
}
void ss_efx_multi_drive_update(SS_EFXMultiDrive *d, bool distortion,
	int drive, int ampType, bool ampOn, bool driveOn) {
	const SS_EFXDrivePreset *preset = distortion ? d->distortion : d->overdrive;
	/* The filters only need a new design when the drive type changes. */
	if(preset != d->preset) {
		d->preset = preset;
		ss_efx_drive_set_preset(&d->drive, preset);
	}
	ss_efx_drive_set_drive(&d->drive, drive);
	if(d->hasBassAmp) ss_efx_bass_amp_sim_set_type(&d->bassAmp, ampType);
	else ss_efx_amp_sim_set_type(&d->amp, ampType);
	d->ampOn = ampOn;
	d->driveOn = driveOn;
}
void ss_efx_multi_drive_set_shelves(SS_EFXMultiDrive *d, int low, int high) {
	if(!d->hasShelves) return;
	ss_efx_shelf_eq_set_low(&d->shelves, SS_EFX_SHELF_LOW_200, ss_efx_shelf_gain(low));
	ss_efx_shelf_eq_set_high(&d->shelves, SS_EFX_SHELF_HIGH_4K, ss_efx_shelf_gain(high));
}
double ss_efx_multi_drive_process(SS_EFXMultiDrive *d, double x) {
	double driven = DRIVE_OUTPUT * ss_efx_drive_process(&d->drive, x * DRIVE_INPUT);
	if(d->hasShelves) driven = ss_efx_shelf_eq_process(&d->shelves, driven);
	/* The amp runs when it is switched off too, so switching it on does not
	 * click. */
	const double amp = d->hasBassAmp
		? ss_efx_bass_amp_sim_process(&d->bassAmp, driven)
		: ss_efx_amp_sim_process(&d->amp, driven);
	if(d->ampOn) driven = amp;
	/* Both paths run, so the drive switch does not click either. */
	return d->driveOn ? driven : d->drive.input * d->bypassGain;
}
void ss_efx_multi_drive_clear(SS_EFXMultiDrive *d) {
	ss_efx_drive_clear(&d->drive);
	if(d->hasShelves) ss_efx_shelf_eq_clear(&d->shelves);
	if(d->hasBassAmp) ss_efx_bass_amp_sim_clear(&d->bassAmp);
	else ss_efx_amp_sim_clear(&d->amp);
}
void ss_efx_multi_drive_free(SS_EFXMultiDrive *d) {
	ss_efx_drive_free(&d->drive);
	ss_efx_amp_sim_free(&d->amp);
}

void ss_efx_multi_phaser_init(SS_EFXMultiPhaser *p, double sr) {
	p->left = 0; p->right = 0;
	ss_efx_phaser_init(&p->phaser, sr);
	p->wet = 0;
}
void ss_efx_multi_phaser_update(SS_EFXMultiPhaser *p, int manual, int rate,
	int depth, int resonance, int mix) {
	SS_EFXPhaser *phaser = &p->phaser;
	ss_efx_phaser_set_manual(phaser, manual);
	ss_efx_phaser_set_rate(phaser, ss_efx_rate2(rate));
	/* The depth word is the chorus swing in ms over 16. */
	ss_efx_phaser_set_depth(phaser, ss_efx_modulation_depth(depth) / 16);
	ss_efx_phaser_set_resonance(phaser, resonance);
	p->wet = ss_efx_level_gain(mix);
}
void ss_efx_multi_phaser_process(SS_EFXMultiPhaser *p, double left, double right) {
	ss_efx_phaser_step(&p->phaser);
	/* The chain runs at 1/8 of the 127/128 input and comes out x 8 the mix
	 * level. */
	const double phased = p->wet * ss_efx_phaser_process(&p->phaser, 0,
		0.5 * (left + right) * STAGE_DRY);
	p->left = left + phased;
	p->right = right + phased;
}
void ss_efx_multi_phaser_clear(SS_EFXMultiPhaser *p) {
	ss_efx_phaser_clear(&p->phaser);
}
void ss_efx_multi_phaser_free(SS_EFXMultiPhaser *p) {
	ss_efx_phaser_free(&p->phaser);
}

void ss_efx_multi_eq_init(SS_EFXMultiEQ *q, double sr) {
	ss_efx_shelf_eq_init(&q->shelves, sr);
	ss_efx_peaking_init(&q->mid, sr);
}
void ss_efx_multi_eq_set_shelves(SS_EFXMultiEQ *q, int low, int high) {
	ss_efx_shelf_eq_set_low(&q->shelves, SS_EFX_SHELF_LOW_200, ss_efx_shelf_gain(low));
	ss_efx_shelf_eq_set_high(&q->shelves, SS_EFX_SHELF_HIGH_4K, ss_efx_shelf_gain(high));
}
void ss_efx_multi_eq_set_mid(SS_EFXMultiEQ *q, int frequency, int qIndex, int gain) {
	ss_efx_peaking_parameters(&q->mid, frequency, qIndex, gain);
}
double ss_efx_multi_eq_process(SS_EFXMultiEQ *q, double x) {
	return ss_efx_peaking_process(&q->mid, ss_efx_shelf_eq_process(&q->shelves, x));
}
void ss_efx_multi_eq_clear(SS_EFXMultiEQ *q) {
	ss_efx_shelf_eq_clear(&q->shelves);
	ss_efx_peaking_clear(&q->mid);
}

void ss_efx_multi_modulation_init(SS_EFXMultiModulation *m, double sr) {
	m->left = 0; m->right = 0;
	ss_gs_lfo_init(&m->lfo, sr);
	ss_gs_mod_delay_init(&m->delay, sr, MODULATION_PRE_DELAY + SS_EFX_SWING_MS, 2);
	ss_gs_mod_delay_set_pre_delay(&m->delay, 0, MODULATION_PRE_DELAY);
	ss_gs_mod_delay_set_pre_delay(&m->delay, 1, MODULATION_PRE_DELAY);
	m->wet = 0;
}
void ss_efx_multi_modulation_update(SS_EFXMultiModulation *m, bool flanger,
	int rate, int depth, int feedback, int wet) {
	SS_GSModulatedDelay *delay = &m->delay;
	ss_gs_mod_delay_set_curve(delay, flanger);
	/* The chorus reads are half a cycle apart, the flanger's together. */
	ss_gs_mod_delay_set_phase(delay, 1, flanger ? 0 : 180);
	ss_gs_mod_delay_set_depth(delay, 0, ss_efx_modulation_depth(depth));
	ss_gs_mod_delay_set_depth(delay, 1, ss_efx_modulation_depth(depth));
	ss_gs_mod_delay_set_feedback(delay, flanger ? ss_efx_feedback_gain(feedback) : 0);
	ss_gs_lfo_set_rate(&m->lfo, ss_efx_rate2(rate));
	m->wet = ss_efx_level_gain(wet);
}
void ss_efx_multi_modulation_set_high_pass(SS_EFXMultiModulation *m,
	double frequency, double gain) {
	ss_gs_fo_highpass_gain(&m->delay.tone, frequency, gain);
}
void ss_efx_multi_modulation_process(SS_EFXMultiModulation *m, double x) {
	ss_gs_mod_delay_process(&m->delay, x * STAGE_DRY, ss_gs_lfo_process(&m->lfo));
	m->left = STAGE_DRY * x + m->wet * m->delay.output[0];
	m->right = STAGE_DRY * x + m->wet * m->delay.output[1];
}
void ss_efx_multi_modulation_clear(SS_EFXMultiModulation *m) {
	ss_gs_lfo_clear(&m->lfo);
	ss_gs_mod_delay_clear(&m->delay);
}
void ss_efx_multi_modulation_free(SS_EFXMultiModulation *m) {
	ss_gs_mod_delay_free(&m->delay);
}

void ss_efx_multi_delay_init(SS_EFXMultiDelay *d, double sr) {
	d->left = 0; d->right = 0;
	ss_gs_tap_delay_init(&d->delay, sr, 1, 640);
	/* The echo is the damped tap, like the other single tap delays. */
	ss_gs_tap_delay_set_damp_taps(&d->delay, true);
	d->feedback = 0; d->wet = 0;
}
void ss_efx_multi_delay_update(SS_EFXMultiDelay *d, int time, int feedback,
	int wet, int damp) {
	ss_gs_tap_delay_set_tap(&d->delay, 0, ss_efx_delay4(time));
	ss_gs_tap_delay_set_hf_damp(&d->delay, ss_efx_hf_damp(damp));
	d->feedback = ss_efx_resonance_gain(feedback) * STAGE_DRY;
	d->wet = ss_efx_level_gain(wet) * STAGE_DRY;
}
void ss_efx_multi_delay_process(SS_EFXMultiDelay *d, double left, double right) {
	SS_GSTapDelay *delay = &d->delay;
	ss_gs_tap_delay_process(delay,
		0.5 * (left + right) + d->feedback * ss_gs_tap_delay_feedback(delay, 1));
	const double echo = d->wet * delay->output[0];
	d->left = STAGE_DRY * left + echo;
	d->right = STAGE_DRY * right + echo;
}
void ss_efx_multi_delay_clear(SS_EFXMultiDelay *d) {
	ss_gs_tap_delay_clear(&d->delay);
}
void ss_efx_multi_delay_free(SS_EFXMultiDelay *d) {
	ss_gs_tap_delay_free(&d->delay);
}
