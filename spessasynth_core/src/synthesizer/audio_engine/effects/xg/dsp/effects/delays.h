/*
 * delays.h
 * The XG delay types: DELAY L,C,R (05 00), DELAY L,R (06 00), ECHO (07 00),
 * CROSS DELAY (08 00). Port of upstream effects/xg/implementation/dsp/effects/delays.ts.
 */
#ifndef SS_XG_DSP_EFFECTS_DELAYS_H
#define SS_XG_DSP_EFFECTS_DELAYS_H

#include "../xg_effect.h"

SS_XGEffect *ss_xg_delay_lcr_new(double sampleRate, SS_DSPDelayMemory *memory, SS_XGBlock block);
SS_XGEffect *ss_xg_delay_lr_new(double sampleRate, SS_DSPDelayMemory *memory, SS_XGBlock block);
SS_XGEffect *ss_xg_echo_new(double sampleRate, SS_DSPDelayMemory *memory, SS_XGBlock block);
SS_XGEffect *ss_xg_cross_delay_new(double sampleRate, SS_DSPDelayMemory *memory, SS_XGBlock block);

#endif /* SS_XG_DSP_EFFECTS_DELAYS_H */
