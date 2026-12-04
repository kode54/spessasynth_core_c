/*
 * auto_wah.h
 * The XG AUTO WAH (4E 00). Port of upstream
 * effects/xg/implementation/dsp/effects/auto_wah.ts.
 */
#ifndef SS_XG_DSP_EFFECTS_AUTO_WAH_H
#define SS_XG_DSP_EFFECTS_AUTO_WAH_H

#include "../xg_effect.h"

SS_XGEffect *ss_xg_auto_wah_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);

#endif /* SS_XG_DSP_EFFECTS_AUTO_WAH_H */
