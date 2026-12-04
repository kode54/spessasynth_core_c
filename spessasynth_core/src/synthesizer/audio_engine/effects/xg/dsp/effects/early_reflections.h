/*
 * early_reflections.h
 * The XG space types: EARLY REF 1/2 (09 00/01), GATE REVERB (0A 00),
 * REVERSE GATE (0B 00), KARAOKE 1-3 (14 00/01/02). Port of upstream
 * effects/xg/implementation/dsp/effects/early_reflections.ts.
 */
#ifndef SS_XG_DSP_EFFECTS_EARLY_REFLECTIONS_H
#define SS_XG_DSP_EFFECTS_EARLY_REFLECTIONS_H

#include "../xg_effect.h"

SS_XGEffect *ss_xg_early_reflection1_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_early_reflection2_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_gate_reverb_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_reverse_gate_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_karaoke1_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_karaoke2_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_karaoke3_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);

#endif /* SS_XG_DSP_EFFECTS_EARLY_REFLECTIONS_H */
