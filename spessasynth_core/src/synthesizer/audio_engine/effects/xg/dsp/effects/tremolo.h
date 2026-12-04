/*
 * tremolo.h
 * The XG TREMOLO (46 00) and AUTO PAN (47 00). Port of upstream
 * effects/xg/implementation/dsp/effects/tremolo.ts.
 */
#ifndef SS_XG_DSP_EFFECTS_TREMOLO_H
#define SS_XG_DSP_EFFECTS_TREMOLO_H

#include "../xg_effect.h"

SS_XGEffect *ss_xg_tremolo_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_auto_pan_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);

#endif /* SS_XG_DSP_EFFECTS_TREMOLO_H */
