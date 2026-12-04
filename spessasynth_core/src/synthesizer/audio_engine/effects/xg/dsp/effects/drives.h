/*
 * drives.h
 * The XG drive types: DISTORTION (49 00), OVER DRIVE (4A 00), AMP SIMULATOR
 * (4B 00). Port of upstream effects/xg/implementation/dsp/effects/drives.ts.
 */
#ifndef SS_XG_DSP_EFFECTS_DRIVES_H
#define SS_XG_DSP_EFFECTS_DRIVES_H

#include "../xg_effect.h"
#include "../blocks/drive_section.h"

/* DISTORTION's input band and output low pass, shared with the auto wah's drive. */
extern const SS_XGDriveVoicing SS_XG_DISTORTION_VOICING;

SS_XGEffect *ss_xg_distortion_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_overdrive_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_amp_simulator_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);

#endif /* SS_XG_DSP_EFFECTS_DRIVES_H */
