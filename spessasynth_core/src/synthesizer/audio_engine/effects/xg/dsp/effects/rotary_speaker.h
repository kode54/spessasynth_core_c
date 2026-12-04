/*
 * rotary_speaker.h
 * The XG ROTARY SP (45 00). Port of upstream
 * effects/xg/implementation/dsp/effects/rotary_speaker.ts.
 */
#ifndef SS_XG_DSP_EFFECTS_ROTARY_SPEAKER_H
#define SS_XG_DSP_EFFECTS_ROTARY_SPEAKER_H

#include "../xg_effect.h"

SS_XGEffect *ss_xg_rotary_speaker_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);

#endif /* SS_XG_DSP_EFFECTS_ROTARY_SPEAKER_H */
