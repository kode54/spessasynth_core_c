/*
 * phasers.h
 * The XG PHASER 1 (48 00) and PHASER 2 (48 08). Port of upstream
 * effects/xg/implementation/dsp/effects/phasers.ts.
 */
#ifndef SS_XG_DSP_EFFECTS_PHASERS_H
#define SS_XG_DSP_EFFECTS_PHASERS_H

#include "../xg_effect.h"

SS_XGEffect *ss_xg_phaser1_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_phaser2_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);

#endif /* SS_XG_DSP_EFFECTS_PHASERS_H */
