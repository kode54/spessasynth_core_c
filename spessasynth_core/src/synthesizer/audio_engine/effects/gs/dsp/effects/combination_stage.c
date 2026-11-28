/*
 * combination_stage.c
 * The chorus, flanger and delay stages of the combinations.  Port of upstream
 * effects/gs/implementation/dsp/effects/combination_stage.ts: the modulation
 * stage is pre delay, rate (Rate1 column), depth and, for the flanger,
 * feedback; the delay stage is delay (Dly3 column), feedback and HF damp.
 * One read of each sits at the shared skew, the rest at the skew of the skewed
 * side.
 */

#include "../insertion_internal.h"
#include "../conversion.h"
#include "../blocks/delay.h"
#include "../blocks/lfo.h"
#include "../blocks/modulated_delay.h"
#include "combination_stage.h"

/* The chorus line holds the 100 ms pre delay and the swing, with a ms to
 * spare; the Dly3 column runs to 500 ms. */
#define COMB_LONGEST_MOD_MS (101.0 + SS_EFX_SWING_MS)
#define COMB_LONGEST_DELAY_MS 500.0

/* The most reads of a stage: two per side of a paired (skewed) modulation
 * stage. */
#define COMB_MAX_READS 4

typedef struct {
	SS_CombStage base;
	SS_GSLfo lfo;
	SS_GSModulatedDelay delay;
	/* Each read's offset from the pre delay in ms. */
	double offsets[COMB_MAX_READS];
	int reads, left_read, right_read;
	bool flanger, paired;
} SS_CombModStage;

typedef struct {
	SS_CombStage base;
	SS_GSTapDelay delay;
	/* The skewed tap's offset in ms. */
	double skew_ms;
	int left_tap, right_tap;
	double feedback;
} SS_CombDelayStage;

static void mod_update(SS_CombStage *self, const uint8_t *p, int base, int feedback) {
	SS_CombModStage *s = (SS_CombModStage *)self;
	ss_gs_lfo_set_rate(&s->lfo, ss_efx_rate1(p[base + 1]));
	const double pre = ss_efx_pre_delay(p[base]);
	const double depth = ss_efx_modulation_depth(p[base + 2]);
	for(int read = 0; read < s->reads; read++) {
		ss_gs_mod_delay_set_pre_delay(&s->delay, read, pre + s->offsets[read]);
		ss_gs_mod_delay_set_depth(&s->delay, read, depth);
	}
	/* Only the flanger has feedback. */
	ss_gs_mod_delay_set_feedback(&s->delay,
		s->flanger ? ss_efx_feedback_gain(feedback) : 0.0);
}

static void mod_process(SS_CombStage *self, double x) {
	SS_CombModStage *s = (SS_CombModStage *)self;
	ss_gs_mod_delay_process(&s->delay, x, ss_gs_lfo_process(&s->lfo));
	const double *const reads = s->delay.output;
	if(s->paired) {
		/* Each side mixes its two reads, half of each. */
		self->left = (reads[s->left_read] + reads[s->left_read + 1]) * 0.5;
		self->right = (reads[s->right_read] + reads[s->right_read + 1]) * 0.5;
	} else {
		self->left = reads[s->left_read];
		self->right = reads[s->right_read];
	}
}

static void mod_clear(SS_CombStage *self) {
	SS_CombModStage *s = (SS_CombModStage *)self;
	ss_gs_lfo_clear(&s->lfo);
	ss_gs_mod_delay_clear(&s->delay);
}

static void delay_update(SS_CombStage *self, const uint8_t *p, int base, int feedback) {
	(void)feedback;
	SS_CombDelayStage *s = (SS_CombDelayStage *)self;
	const double time = ss_efx_delay3(p[base]);
	ss_gs_tap_delay_set_tap(&s->delay, 0, time);
	/* The shortest delay is one 32 kHz sample, so an earlier tap is never
	 * ahead of the input. */
	ss_gs_tap_delay_set_tap(&s->delay, 1, time + s->skew_ms);
	s->feedback = ss_efx_feedback_gain(p[base + 1]);
	ss_gs_tap_delay_set_hf_damp(&s->delay, ss_efx_hf_damp(p[base + 2]));
}

static void delay_process(SS_CombStage *self, double x) {
	SS_CombDelayStage *s = (SS_CombDelayStage *)self;
	ss_gs_tap_delay_process(&s->delay,
		x + ss_gs_tap_delay_feedback(&s->delay, 1) * s->feedback);
	self->left = s->delay.output[s->left_tap];
	self->right = s->delay.output[s->right_tap];
}

static void delay_clear(SS_CombStage *self) {
	ss_gs_tap_delay_clear(&((SS_CombDelayStage *)self)->delay);
}

SS_CombStage *ss_comb_mod_stage_create(int kind, double sample_rate, int skew,
	bool paired) {
	const bool flanger = kind == SS_COMB_STAGE_FLANGER;
	SS_CombModStage *s = (SS_CombModStage *)calloc(1, sizeof(*s));
	if(!s) return NULL;
	s->base.kind = flanger ? SS_COMB_STAGE_FLANGER : SS_COMB_STAGE_CHORUS;
	s->base.update = mod_update;
	s->base.process = mod_process;
	s->base.clear = mod_clear;
	s->flanger = flanger;
	s->paired = paired;
	const int per_side = paired ? 2 : 1;
	/* A paired stage that is not skewed has one pair for both sides. */
	const int skewed = paired && skew == 0 ? 0 : per_side;
	s->reads = skewed + per_side;
	for(int read = skewed; read < s->reads; read++) {
		s->offsets[read] = skew * SS_EFX_STEP_MS;
	}
	s->left_read = skew > 0 ? 0 : skewed;
	s->right_read = skew > 0 ? skewed : 0;
	ss_gs_lfo_init(&s->lfo, sample_rate);
	if(!ss_gs_mod_delay_init(&s->delay, sample_rate, COMB_LONGEST_MOD_MS, s->reads)) {
		free(s);
		return NULL;
	}
	ss_gs_mod_delay_set_curve(&s->delay, flanger);
	if(paired) {
		for(int read = 1; read < s->reads; read += 2) {
			ss_gs_mod_delay_set_phase(&s->delay, read, 180.0);
		}
	} else {
		/* The right read is 180 degrees off for the chorus, in phase for the
		 * flanger (on the hardware too). */
		ss_gs_mod_delay_set_phase(&s->delay, s->right_read, flanger ? 0.0 : 180.0);
	}
	return &s->base;
}

static SS_CombStage *create_delay_stage(double sample_rate, int skew) {
	SS_CombDelayStage *s = (SS_CombDelayStage *)calloc(1, sizeof(*s));
	if(!s) return NULL;
	s->base.update = delay_update;
	s->base.process = delay_process;
	s->base.clear = delay_clear;
	s->skew_ms = skew * SS_EFX_STEP_MS;
	s->left_tap = skew > 0 ? 0 : 1;
	s->right_tap = skew > 0 ? 1 : 0;
	if(!ss_gs_tap_delay_init(&s->delay, sample_rate, 2, COMB_LONGEST_DELAY_MS)) {
		free(s);
		return NULL;
	}
	ss_gs_tap_delay_set_damp_taps(&s->delay, true);
	return &s->base;
}

SS_CombStage *ss_comb_stage_create(int kind, double sample_rate, int skew) {
	if(kind == SS_COMB_STAGE_DELAY) {
		return create_delay_stage(sample_rate, skew);
	}
	/* A skewed side of a modulation stage reads both sides of its pair. */
	return ss_comb_mod_stage_create(kind, sample_rate, skew, skew > 0);
}

void ss_comb_stage_free(SS_CombStage *stage) {
	if(!stage) return;
	if(stage->update == delay_update) {
		ss_gs_tap_delay_free(&((SS_CombDelayStage *)stage)->delay);
	} else {
		ss_gs_mod_delay_free(&((SS_CombModStage *)stage)->delay);
	}
	free(stage);
}
