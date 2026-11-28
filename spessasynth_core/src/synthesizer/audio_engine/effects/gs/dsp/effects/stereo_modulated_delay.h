/*
 * stereo_modulated_delay.h
 * The shared stage of the three stereo modulated-delay types: an LFO (the step
 * flanger steps its phase), two modulated delay lines, and the balance plus
 * 2-band EQ on the way out. Port of upstream
 * effects/gs/implementation/dsp/effects/stereo_modulated_delay.ts.
 */
#ifndef SS_GS_EFFECTS_STEREO_MODULATED_DELAY_H
#define SS_GS_EFFECTS_STEREO_MODULATED_DELAY_H

#include <stdbool.h>
#include <stdint.h>

#include "../blocks/lfo.h"
#include "../blocks/modulated_delay.h"
#include "../blocks/stereo_output.h"
#include "../insertion_internal.h"

/* The longest read, in ms: the 100 ms maximum pre delay and the swing, with a
 * ms to spare. */
#define SS_SMD_LONGEST_MS (101.0 + SS_EFX_SWING_MS)

typedef struct SS_StereoModDelayFX SS_StereoModDelayFX;

struct SS_StereoModDelayFX {
	SS_InsertionProcessor base;
	double sample_rate;
	const uint8_t *defaults;
	uint8_t parameters[20];
	uint8_t param_max[20];
	uint8_t param_min[20];
	int8_t control[2];
	SS_GSLfo lfo;
	SS_GSModulatedDelay delay_l;
	SS_GSModulatedDelay delay_r;
	SS_GSStereoOutput output;
	/* The step flanger: its phase only advances on the steps of a second clock,
	 * which starts at zero and re-arms one step after firing. */
	bool stepped;
	double step_increment;
	double step_clock;
	double held_phase;
	/* The type applies its parameters. */
	void (*update)(SS_StereoModDelayFX *self);
};

/** Sets the vtable, the parameters and the blocks, with `reads` reads on each
 *  line (Space D has two, mixing each side from both lines). The type's
 *  constructor finishes (its extra settings, then reset).  The vtable's free
 *  releases the two lines and this struct; a type that allocates more
 *  overrides it. */
bool ss_efx_stereo_mod_delay_init(SS_StereoModDelayFX *e, uint32_t type, uint32_t sample_rate,
	const uint8_t *defaults, void (*update)(SS_StereoModDelayFX *), int reads);
/** Dry + wet per side through the balance and the 2-band EQ, from the level
 *  parameter. */
void ss_efx_stereo_mod_delay_set_output(SS_StereoModDelayFX *e, int balance, int low, int high,
	int level);
/** A control-scaled parameter, clamped to the byte range. */
int ss_efx_stereo_mod_delay_controlled(const SS_StereoModDelayFX *e, int source, int parameter);

#endif /* SS_GS_EFFECTS_STEREO_MODULATED_DELAY_H */
