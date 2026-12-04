/*
 * choruses.h
 * The XG chorus block / modulation chorus types: CHORUS 1-4, GM CHORUS 1-4,
 * FB CHORUS, FLANGER 1-3, GM FLANGER, CELESTE 1-4. Port of upstream
 * effects/xg/implementation/dsp/effects/choruses.ts.
 */
#ifndef SS_XG_DSP_EFFECTS_CHORUSES_H
#define SS_XG_DSP_EFFECTS_CHORUSES_H

#include "../xg_effect.h"

SS_XGEffect *ss_xg_chorus1_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_chorus2_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_chorus3_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_chorus4_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_gm_chorus1_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_gm_chorus2_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_gm_chorus3_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_gm_chorus4_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_fb_chorus_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_flanger1_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_flanger2_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_flanger3_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_gm_flanger_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_celeste1_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_celeste2_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_celeste3_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_celeste4_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);

#endif /* SS_XG_DSP_EFFECTS_CHORUSES_H */
