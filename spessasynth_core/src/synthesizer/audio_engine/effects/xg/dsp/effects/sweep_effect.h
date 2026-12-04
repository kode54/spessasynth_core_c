/*
 * sweep_effect.h
 * The shared base of the phasers and auto wah: the stereo input EQ (parameters
 * 6-9), the equal power Dry/Wet, and a triangle LFO sweeping parameter 3 from its
 * value up toward 127 by the depth. Port of upstream
 * effects/xg/implementation/dsp/effects/sweep_effect.ts (base helpers).
 */
#ifndef SS_XG_DSP_EFFECTS_SWEEP_EFFECT_H
#define SS_XG_DSP_EFFECTS_SWEEP_EFFECT_H

#include <stdint.h>
#include "../blocks/input_eq.h"
#include "../../../dsp/lfo.h"

typedef struct {
	SS_XGInputEQ eq;
	SS_DSPLfo lfo;
	double bottom, span;   /* sweep bottom and span, in values of parameter 3 */
} SweepCommon;

void ss_xg_sweep_init(SweepCommon *s, double sampleRate);
void ss_xg_sweep_clear(SweepCommon *s);
/* eq + LFO rate + bottom/span; the type then designs its filter from the sweep. */
void ss_xg_sweep_update_begin(SweepCommon *s, const int16_t *p);

#endif /* SS_XG_DSP_EFFECTS_SWEEP_EFFECT_H */
