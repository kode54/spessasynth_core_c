/*
 * parallel_stage.c
 * The drive, phaser, auto wah and rotary stages of the parallel combinations.
 * Port of upstream effects/gs/implementation/dsp/effects/parallel_stage.ts:
 * the drive is the preset named by its type byte (OD, DS) with the amp
 * simulator; the phaser mixes its wet output back into its input; the wah
 * runs its output stage at 4; the rotary puts its horn and drum microphones
 * on the left and the right output, one 32 kHz sample late for the drum side
 * already.
 */

#include "../insertion_internal.h"
#include "../conversion.h"
#include "../glue.h"
#include "../blocks/amp_simulator.h"
#include "../blocks/drive.h"
#include "../blocks/phaser.h"
#include "../blocks/rotary.h"
#include "../blocks/wah.h"
#include "parallel_stage.h"

static void stage_no_settle(SS_ParallelStage *self) { (void)self; }

/* OD1 / OD2's drive: type, drive (EFX control), amp type, amp switch. */
typedef struct {
	SS_ParallelStage base;
	SS_EFXDrive drive;
	SS_EFXAmpSim amp;
	bool amp_on;
} SS_ParallelDriveStage;

static void drive_stage_update(SS_ParallelStage *self, const uint8_t *p, int base,
	int control) {
	SS_ParallelDriveStage *s = (SS_ParallelDriveStage *)self;
	/* Both drives name their own preset, unlike the series combinations,
	 * which fix it by type. */
	ss_efx_drive_set_preset(&s->drive,
		p[base] == 1 ? &SS_EFX_DRIVE_GUITAR_DISTORTION_HP : &SS_EFX_DRIVE_GUITAR_OVERDRIVE);
	ss_efx_drive_set_drive(&s->drive, control);
	ss_efx_amp_sim_set_type(&s->amp, p[base + 2]);
	s->amp_on = p[base + 3] == 1;
}

static void drive_stage_process(SS_ParallelStage *self, double x) {
	SS_ParallelDriveStage *s = (SS_ParallelDriveStage *)self;
	double y = ss_efx_drive_process(&s->drive, x);
	/* The amp runs when it is switched off too, so switching it on does not
	 * click. */
	const double amp = ss_efx_amp_sim_process(&s->amp, y);
	if(s->amp_on) y = amp;
	self->left = self->right = y;
}

static void drive_stage_clear(SS_ParallelStage *self) {
	SS_ParallelDriveStage *s = (SS_ParallelDriveStage *)self;
	ss_efx_drive_clear(&s->drive);
	ss_efx_amp_sim_clear(&s->amp);
}

/* The phaser mixed with its input: manual, rate (EFX control), depth,
 * resonance, mix. */
typedef struct {
	SS_ParallelStage base;
	SS_EFXPhaser phaser;
	double wet;
} SS_ParallelPhaserStage;

static void phaser_stage_update(SS_ParallelStage *self, const uint8_t *p, int base,
	int control) {
	SS_ParallelPhaserStage *s = (SS_ParallelPhaserStage *)self;
	ss_efx_phaser_set_manual(&s->phaser, p[base]);
	ss_efx_phaser_set_rate(&s->phaser, ss_efx_rate1(control));
	/* The depth word is the chorus swing in ms over 16. */
	ss_efx_phaser_set_depth(&s->phaser, ss_efx_modulation_depth(p[base + 2]) / 16.0);
	ss_efx_phaser_set_resonance(&s->phaser, p[base + 3]);
	/* The chain runs at 1/8 of the input and comes out x 8 the mix level. */
	s->wet = ss_efx_level_gain(p[base + 4]);
}

static void phaser_stage_process(SS_ParallelStage *self, double x) {
	SS_ParallelPhaserStage *s = (SS_ParallelPhaserStage *)self;
	ss_efx_phaser_step(&s->phaser);
	self->left = self->right = x + s->wet * ss_efx_phaser_process(&s->phaser, 0, x);
}

static void phaser_stage_clear(SS_ParallelStage *self) {
	ss_efx_phaser_clear(&((SS_ParallelPhaserStage *)self)->phaser);
}

/* The auto wah: filter type, sens, manual (EFX control), peak, rate, depth,
 * polarity. */
typedef struct {
	SS_ParallelStage base;
	SS_EFXWah wah;
} SS_ParallelWahStage;

static void wah_stage_update(SS_ParallelStage *self, const uint8_t *p, int base,
	int control) {
	SS_ParallelWahStage *s = (SS_ParallelWahStage *)self;
	ss_efx_wah_set_filter_type(&s->wah, p[base] == 1);
	ss_efx_wah_set_peak(&s->wah, p[base + 3]);
	ss_efx_wah_set_sensitivity(&s->wah, ss_efx_level_gain(p[base + 1]));
	ss_efx_wah_set_manual(&s->wah, ss_efx_level_gain(control));
	ss_efx_wah_set_rate(&s->wah, ss_efx_rate1(p[base + 4]));
	/* The depth word is the chorus swing in ms over 16. */
	ss_efx_wah_set_depth(&s->wah, ss_efx_modulation_depth(p[base + 5]) / 16.0);
	ss_efx_wah_set_polarity(&s->wah, p[base + 6] == 1);
}

static void wah_stage_process(SS_ParallelStage *self, double x) {
	/* The wah's output stage has a gain of 4. */
	self->left = self->right =
		4.0 * ss_efx_wah_process(&((SS_ParallelWahStage *)self)->wah, x);
}

static void wah_stage_clear(SS_ParallelStage *self) {
	ss_efx_wah_clear(&((SS_ParallelWahStage *)self)->wah);
}

/* The rotary: low and high slow, fast, accel and level, separation, speed
 * (EFX control: slow below 64, fast from there). */
typedef struct {
	SS_ParallelStage base;
	SS_GSRotary rotary;
} SS_ParallelRotaryStage;

static void rotary_stage_update(SS_ParallelStage *self, const uint8_t *p, int base,
	int control) {
	SS_ParallelRotaryStage *s = (SS_ParallelRotaryStage *)self;
	const bool fast = control >= 64;
	/* The rates are the high (horn) and low (drum) ones, on the Rate1
	 * column. */
	ss_gs_rotary_set_rates(&s->rotary,
		ss_efx_rate1(p[base + (fast ? 5 : 4)]),
		ss_efx_rate1(p[base + (fast ? 1 : 0)]));
	ss_gs_rotary_set_acceleration(&s->rotary,
		ss_efx_slew_time(p[base + 6]), ss_efx_slew_time(p[base + 2]));
	ss_gs_rotary_set_levels(&s->rotary,
		ss_efx_level_gain(p[base + 7]), ss_efx_level_gain(p[base + 3]));
	ss_gs_rotary_set_separation(&s->rotary, ss_efx_level_gain(p[base + 8]));
}

static void rotary_stage_process(SS_ParallelStage *self, double x) {
	SS_ParallelRotaryStage *s = (SS_ParallelRotaryStage *)self;
	ss_gs_rotary_process(&s->rotary, x);
	/* The microphones go to the outputs with the effect's pan. */
	self->left = s->rotary.left;
	self->right = s->rotary.right;
}

static void rotary_stage_clear(SS_ParallelStage *self) {
	ss_gs_rotary_clear(&((SS_ParallelRotaryStage *)self)->rotary);
}

static void rotary_stage_settle(SS_ParallelStage *self) {
	ss_gs_rotary_settle(&((SS_ParallelRotaryStage *)self)->rotary);
}

SS_ParallelStage *ss_parallel_stage_create(int kind, double sample_rate) {
	SS_ParallelStage *s = NULL;
	switch(kind) {
		case SS_PARALLEL_DRIVE:
			s = (SS_ParallelStage *)calloc(1, sizeof(SS_ParallelDriveStage));
			if(s) {
				s->target = 1;
				s->update = drive_stage_update;
				s->process = drive_stage_process;
				s->clear = drive_stage_clear;
				s->settle = stage_no_settle;
				ss_efx_drive_init(&((SS_ParallelDriveStage *)s)->drive, sample_rate);
				ss_efx_amp_sim_init(&((SS_ParallelDriveStage *)s)->amp, sample_rate);
			}
			break;
		case SS_PARALLEL_PHASER:
			s = (SS_ParallelStage *)calloc(1, sizeof(SS_ParallelPhaserStage));
			if(s) {
				s->target = 1;
				s->update = phaser_stage_update;
				s->process = phaser_stage_process;
				s->clear = phaser_stage_clear;
				s->settle = stage_no_settle;
				/* The parallel phaser is a single channel chain. */
				ss_efx_phaser_init(&((SS_ParallelPhaserStage *)s)->phaser, sample_rate);
			}
			break;
		case SS_PARALLEL_WAH:
			s = (SS_ParallelStage *)calloc(1, sizeof(SS_ParallelWahStage));
			if(s) {
				s->target = 2;
				s->update = wah_stage_update;
				s->process = wah_stage_process;
				s->clear = wah_stage_clear;
				s->settle = stage_no_settle;
				ss_efx_wah_init(&((SS_ParallelWahStage *)s)->wah, sample_rate);
			}
			break;
		case SS_PARALLEL_ROTARY:
			s = (SS_ParallelStage *)calloc(1, sizeof(SS_ParallelRotaryStage));
			if(s) {
				s->target = 9;
				s->update = rotary_stage_update;
				s->process = rotary_stage_process;
				s->clear = rotary_stage_clear;
				s->settle = rotary_stage_settle;
				s->lagged = true;
				/* The drum's reads already sit a 32 kHz sample late. */
				ss_gs_rotary_init(&((SS_ParallelRotaryStage *)s)->rotary, sample_rate);
			}
			break;
	}
	if(!s) return NULL;
	s->kind = kind;
	return s;
}

void ss_parallel_stage_free(SS_ParallelStage *stage) {
	if(!stage) return;
	switch(stage->kind) {
		case SS_PARALLEL_DRIVE:
			ss_efx_amp_sim_free(&((SS_ParallelDriveStage *)stage)->amp);
			ss_efx_drive_free(&((SS_ParallelDriveStage *)stage)->drive);
			break;
		case SS_PARALLEL_ROTARY:
			ss_gs_rotary_free(&((SS_ParallelRotaryStage *)stage)->rotary);
			break;
		case SS_PARALLEL_PHASER:
			ss_efx_phaser_free(&((SS_ParallelPhaserStage *)stage)->phaser);
			break;
		case SS_PARALLEL_WAH:
			break;
	}
	free(stage);
}
