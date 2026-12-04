/*
 * eq.h
 * The XG EQ types: 2BAND EQ (4D 00) and 3BAND EQ (4C 00). Port of upstream
 * effects/xg/implementation/dsp/effects/{two_band_eq,three_band_eq}.ts.
 */
#ifndef SS_XG_DSP_EFFECTS_EQ_H
#define SS_XG_DSP_EFFECTS_EQ_H

#include "../xg_effect.h"

SS_XGEffect *ss_xg_two_band_eq_new(double sampleRate, SS_DSPDelayMemory *memory, SS_XGBlock block);
SS_XGEffect *ss_xg_three_band_eq_new(double sampleRate, SS_DSPDelayMemory *memory, SS_XGBlock block);

#endif /* SS_XG_DSP_EFFECTS_EQ_H */
