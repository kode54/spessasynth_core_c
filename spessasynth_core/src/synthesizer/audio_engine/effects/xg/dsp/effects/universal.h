/*
 * universal.h
 * The two universal XG types: THRU (input unchanged in both connections, the system
 * level reference) and NO EFFECT (silence). Port of upstream
 * effects/xg/implementation/dsp/effects/{thru,no_effect}.ts.
 */
#ifndef SS_XG_DSP_EFFECTS_UNIVERSAL_H
#define SS_XG_DSP_EFFECTS_UNIVERSAL_H

#include "../xg_effect.h"

SS_XGEffect *ss_xg_thru_new(double sampleRate, SS_DSPDelayMemory *memory, SS_XGBlock block);
SS_XGEffect *ss_xg_no_effect_new(double sampleRate, SS_DSPDelayMemory *memory, SS_XGBlock block);

#endif /* SS_XG_DSP_EFFECTS_UNIVERSAL_H */
