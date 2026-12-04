/*
 * symphonic.h
 * The XG SYMPHONIC (44 00). Port of upstream
 * effects/xg/implementation/dsp/effects/symphonic.ts.
 */
#ifndef SS_XG_DSP_EFFECTS_SYMPHONIC_H
#define SS_XG_DSP_EFFECTS_SYMPHONIC_H

#include "../xg_effect.h"

SS_XGEffect *ss_xg_symphonic_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);

#endif /* SS_XG_DSP_EFFECTS_SYMPHONIC_H */
