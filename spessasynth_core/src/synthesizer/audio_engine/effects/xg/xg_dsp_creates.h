/*
 * xg_dsp_creates.h
 * Internal per-type XG DSP create functions, shared between the reverb/chorus
 * blocks and the variation block (which reuses those programs with
 * variation=true). Not part of the public API.
 */
#ifndef SS_XG_DSP_CREATES_H
#define SS_XG_DSP_CREATES_H

#if __has_include(<spessasynth_core/xg_effect.h>)
#include <spessasynth_core/xg_effect.h>
#else
#include "spessasynth/synthesizer/dsp/xg_effect.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Reverb programs (xg_reverb.c). */
SS_XGEffectProcessor *rev_hall1(double, int, float *, bool);
SS_XGEffectProcessor *rev_hall2(double, int, float *, bool);
SS_XGEffectProcessor *rev_hall_m(double, int, float *, bool);
SS_XGEffectProcessor *rev_hall_l(double, int, float *, bool);
SS_XGEffectProcessor *rev_room1(double, int, float *, bool);
SS_XGEffectProcessor *rev_room2(double, int, float *, bool);
SS_XGEffectProcessor *rev_room3(double, int, float *, bool);
SS_XGEffectProcessor *rev_room_s(double, int, float *, bool);
SS_XGEffectProcessor *rev_room_m(double, int, float *, bool);
SS_XGEffectProcessor *rev_room_l(double, int, float *, bool);
SS_XGEffectProcessor *rev_stage1(double, int, float *, bool);
SS_XGEffectProcessor *rev_stage2(double, int, float *, bool);
SS_XGEffectProcessor *rev_plate(double, int, float *, bool);
SS_XGEffectProcessor *rev_gm_plate(double, int, float *, bool);
SS_XGEffectProcessor *rev_white_room(double, int, float *, bool);
SS_XGEffectProcessor *rev_tunnel(double, int, float *, bool);
SS_XGEffectProcessor *rev_basement(double, int, float *, bool);

/* Chorus programs (xg_chorus.c). */
SS_XGEffectProcessor *cho_chorus1(double, int, float *, bool);
SS_XGEffectProcessor *cho_chorus2(double, int, float *, bool);
SS_XGEffectProcessor *cho_chorus3(double, int, float *, bool);
SS_XGEffectProcessor *cho_chorus4(double, int, float *, bool);
SS_XGEffectProcessor *cho_gm_chorus1(double, int, float *, bool);
SS_XGEffectProcessor *cho_gm_chorus2(double, int, float *, bool);
SS_XGEffectProcessor *cho_gm_chorus3(double, int, float *, bool);
SS_XGEffectProcessor *cho_gm_chorus4(double, int, float *, bool);
SS_XGEffectProcessor *cho_fb_chorus(double, int, float *, bool);
SS_XGEffectProcessor *cho_celeste1(double, int, float *, bool);
SS_XGEffectProcessor *cho_celeste2(double, int, float *, bool);
SS_XGEffectProcessor *cho_celeste3(double, int, float *, bool);
SS_XGEffectProcessor *cho_celeste4(double, int, float *, bool);
SS_XGEffectProcessor *cho_flanger1(double, int, float *, bool);
SS_XGEffectProcessor *cho_flanger2(double, int, float *, bool);
SS_XGEffectProcessor *cho_flanger3(double, int, float *, bool);
SS_XGEffectProcessor *cho_gm_flanger(double, int, float *, bool);

/* Variation delay programs (xg_delay.c). */
SS_XGEffectProcessor *ss_xg_delay_lcr_create(double, int, float *, bool);
SS_XGEffectProcessor *ss_xg_delay_lr_create(double, int, float *, bool);
SS_XGEffectProcessor *ss_xg_echo_create(double, int, float *, bool);
SS_XGEffectProcessor *ss_xg_cross_delay_create(double, int, float *, bool);

/* Category-0 variation modulation programs (xg_tremolo.c, xg_modulation.c). */
SS_XGEffectProcessor *ss_xg_tremolo_create(double, int, float *, bool);
SS_XGEffectProcessor *ss_xg_auto_pan_create(double, int, float *, bool);
SS_XGEffectProcessor *ss_xg_symphonic_create(double, int, float *, bool);
SS_XGEffectProcessor *ss_xg_rotary_create(double, int, float *, bool);
SS_XGEffectProcessor *ss_xg_two_band_eq_create(double, int, float *, bool);

/* Category-2 mono variation programs (xg_mono_effects.c). */
SS_XGEffectProcessor *ss_xg_three_band_eq_create(double, int, float *, bool);
SS_XGEffectProcessor *ss_xg_er1_create(double, int, float *, bool);
SS_XGEffectProcessor *ss_xg_er2_create(double, int, float *, bool);
SS_XGEffectProcessor *ss_xg_gate_reverb_create(double, int, float *, bool);
SS_XGEffectProcessor *ss_xg_reverse_gate_create(double, int, float *, bool);

/* Category-2 distortion programs (xg_distortion.c). */
SS_XGEffectProcessor *ss_xg_distortion_create(double, int, float *, bool);
SS_XGEffectProcessor *ss_xg_overdrive_create(double, int, float *, bool);
SS_XGEffectProcessor *ss_xg_amp_sim_create(double, int, float *, bool);

/* Category-3 filter + category-1 phaser programs (xg_filter_effects.c). */
SS_XGEffectProcessor *ss_xg_karaoke1_create(double, int, float *, bool);
SS_XGEffectProcessor *ss_xg_karaoke2_create(double, int, float *, bool);
SS_XGEffectProcessor *ss_xg_karaoke3_create(double, int, float *, bool);
SS_XGEffectProcessor *ss_xg_auto_wah_create(double, int, float *, bool);
SS_XGEffectProcessor *ss_xg_phaser1_create(double, int, float *, bool);
SS_XGEffectProcessor *ss_xg_phaser2_create(double, int, float *, bool);

#ifdef __cplusplus
}
#endif

#endif /* SS_XG_DSP_CREATES_H */