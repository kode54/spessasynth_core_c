/**
 * stereo_chorus_flanger.c
 * St. Chorus (0x0142) and St. Flanger (0x0123) — the Sound Canvas VA model.
 * Port of upstream effects/gs/implementation/dsp/effects/stereo_chorus_flanger.ts
 * (+ stereo_chorus.ts, stereo_flanger.ts): per channel a tone filter into a
 * modulated delay on its own line, one LFO for both (the right read offset by
 * the phase), then the balance and the 2-band EQ. Parameters: 1 filter type
 * (off, LPF, HPF), 2 cutoff (Cut column), 3 pre delay, 4 rate (Rate1 column),
 * 5 depth, 6 feedback (flanger), 7 phase, 16 balance, 17 low gain, 18 high
 * gain, 20 level. EFX control source 1 modulates the rate, source 2 the
 * balance (chorus) or the feedback (flanger). The flanger squares its LFO's
 * triangle and feeds its read back; the chorus has neither.
 */

#include "../insertion_internal.h"
#include "../glue.h"
#include "../conversion.h"
#include "stereo_modulated_delay.h"

/* The line write's gain, inside the loop. */
#define LINE_GAIN (127.0 / 128.0)

typedef struct {
	SS_StereoModDelayFX base;
	bool flanger;
} SS_StereoChorusFlangerFX;

static const uint8_t SC_DEFAULTS[20] = {
	0x00, 0x00, 0x0a, 0x08, 0x6f, 0x00, 0x5a, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x40, 0x00, 0x68
};
static const uint8_t SF_DEFAULTS[20] = {
	0x00, 0x00, 0x10, 0x0b, 0x18, 0x68, 0x5a, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x40, 0x40, 0x00, 0x68
};

static void cf_update(SS_StereoModDelayFX *self) {
	SS_StereoChorusFlangerFX *e = (SS_StereoChorusFlangerFX *)self;
	const uint8_t *p = self->parameters;
	ss_gs_lfo_set_rate(&self->lfo, ss_efx_rate1(ss_efx_stereo_mod_delay_controlled(self, 0, 3)));
	const double feedback = e->flanger
		? ss_efx_feedback_gain(ss_efx_stereo_mod_delay_controlled(self, 1, 5)) : 0;
	SS_GSModulatedDelay *const delays[2] = { &self->delay_l, &self->delay_r };
	for(int i = 0; i < 2; i++) {
		SS_GSModulatedDelay *d = delays[i];
		ss_gs_mod_delay_set_curve(d, e->flanger);
		ss_gs_mod_delay_set_pre_delay(d, 0, ss_efx_pre_delay(p[2]));
		ss_gs_mod_delay_set_depth(d, 0, ss_efx_modulation_depth(p[4]));
		ss_gs_mod_delay_set_feedback(d, feedback);
		/* Off is one more 127/128. */
		if(p[0] == 0) ss_gs_fo_gain(&d->tone, LINE_GAIN * (127.0 / 128.0));
		else ss_gs_fo_tone(&d->tone, p[0] == 2, ss_efx_cutoff(p[1]), LINE_GAIN);
	}
	ss_gs_mod_delay_set_phase(&self->delay_r, 0, ss_efx_chorus_phase(p[6]));
	ss_efx_stereo_mod_delay_set_output(self,
		e->flanger ? p[15] : ss_efx_stereo_mod_delay_controlled(self, 1, 15),
		p[16], p[17], p[19]);
}

static SS_InsertionProcessor *cf_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size, const uint8_t *defaults, bool flanger) {
	(void)max_buf_size;
	SS_StereoChorusFlangerFX *e = (SS_StereoChorusFlangerFX *)calloc(1, sizeof(*e));
	if(!e) return NULL;
	if(!ss_efx_stereo_mod_delay_init(&e->base, type, sample_rate, defaults, cf_update, 1)) {
		free(e);
		return NULL;
	}
	e->flanger = flanger;
	/* The filter type switch. */
	e->base.param_max[0] = 2;
	e->base.base.reset(&e->base.base);
	return &e->base.base;
}

SS_InsertionProcessor *ss_insertion_stereo_chorus_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	return cf_create(type, sample_rate, max_buf_size, SC_DEFAULTS, false);
}

SS_InsertionProcessor *ss_insertion_stereo_flanger_create(uint32_t type, uint32_t sample_rate,
	uint32_t max_buf_size) {
	return cf_create(type, sample_rate, max_buf_size, SF_DEFAULTS, true);
}
