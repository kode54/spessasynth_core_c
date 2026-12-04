/*
 * reverbs.h
 * The XG reverb types: HALL 1/2/M/L, ROOM 1/2/3/S/M/L, STAGE 1/2, PLATE,
 * GM PLATE, and the shaped rooms WHITE ROOM, TUNNEL, CANYON, BASEMENT.
 * Port of upstream effects/xg/implementation/dsp/effects/reverbs.ts.
 */
#ifndef SS_XG_DSP_EFFECTS_REVERBS_H
#define SS_XG_DSP_EFFECTS_REVERBS_H

#include "../xg_effect.h"

SS_XGEffect *ss_xg_hall1_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_hall2_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_hallm_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_halll_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_room1_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_room2_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_room3_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_rooms_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_roomm_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_rooml_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_stage1_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_stage2_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_plate_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_gm_plate_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_white_room_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_tunnel_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_canyon_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);
SS_XGEffect *ss_xg_basement_new(double sr, SS_DSPDelayMemory *m, SS_XGBlock b);

#endif /* SS_XG_DSP_EFFECTS_REVERBS_H */
