/*
 * effect_list.c
 * Port of upstream effects/xg/implementation/dsp/effect_list.ts.
 * STAGE 3 SCAFFOLD: only the universal types anchor each block; the full MU2000 type
 * lists are added as the effect families are ported (stage 4).
 */
#include "effect_list.h"
#include "effects/universal.h"
#include "effects/eq.h"
#include "effects/delays.h"
#include "effects/choruses.h"
#include "effects/tremolo.h"
#include "effects/phasers.h"
#include "effects/drives.h"
#include "effects/auto_wah.h"
#include "effects/symphonic.h"
#include "effects/rotary_speaker.h"
#include "effects/early_reflections.h"

const SS_XGEffectEntry SS_XG_REVERB_TYPES[] = {
	{ 0x0000, ss_xg_no_effect_new },
	{ 0x4000, ss_xg_thru_new },
};
const size_t SS_XG_REVERB_TYPE_COUNT = sizeof(SS_XG_REVERB_TYPES) / sizeof(SS_XG_REVERB_TYPES[0]);

const SS_XGEffectEntry SS_XG_CHORUS_TYPES[] = {
	{ 0x0000, ss_xg_no_effect_new },
	{ 0x4100, ss_xg_chorus1_new },
	{ 0x4101, ss_xg_chorus2_new },
	{ 0x4102, ss_xg_chorus3_new },
	{ 0x4103, ss_xg_gm_chorus1_new },
	{ 0x4104, ss_xg_gm_chorus2_new },
	{ 0x4105, ss_xg_gm_chorus3_new },
	{ 0x4106, ss_xg_gm_chorus4_new },
	{ 0x4107, ss_xg_fb_chorus_new },
	{ 0x4108, ss_xg_chorus4_new },
	{ 0x4200, ss_xg_celeste1_new },
	{ 0x4201, ss_xg_celeste2_new },
	{ 0x4202, ss_xg_celeste3_new },
	{ 0x4208, ss_xg_celeste4_new },
	{ 0x4300, ss_xg_flanger1_new },
	{ 0x4301, ss_xg_flanger2_new },
	{ 0x4307, ss_xg_gm_flanger_new },
	{ 0x4308, ss_xg_flanger3_new },
};
const size_t SS_XG_CHORUS_TYPE_COUNT = sizeof(SS_XG_CHORUS_TYPES) / sizeof(SS_XG_CHORUS_TYPES[0]);

const SS_XGEffectEntry SS_XG_VARIATION_TYPES[] = {
	{ 0x0000, ss_xg_no_effect_new },
	{ 0x4000, ss_xg_thru_new },
	{ 0x0500, ss_xg_delay_lcr_new },
	{ 0x0600, ss_xg_delay_lr_new },
	{ 0x0700, ss_xg_echo_new },
	{ 0x0800, ss_xg_cross_delay_new },
	{ 0x0900, ss_xg_early_reflection1_new },
	{ 0x0901, ss_xg_early_reflection2_new },
	{ 0x0A00, ss_xg_gate_reverb_new },
	{ 0x0B00, ss_xg_reverse_gate_new },
	{ 0x1400, ss_xg_karaoke1_new },
	{ 0x1401, ss_xg_karaoke2_new },
	{ 0x1402, ss_xg_karaoke3_new },
	{ 0x4100, ss_xg_chorus1_new },
	{ 0x4101, ss_xg_chorus2_new },
	{ 0x4102, ss_xg_chorus3_new },
	{ 0x4108, ss_xg_chorus4_new },
	{ 0x4200, ss_xg_celeste1_new },
	{ 0x4201, ss_xg_celeste2_new },
	{ 0x4202, ss_xg_celeste3_new },
	{ 0x4208, ss_xg_celeste4_new },
	{ 0x4300, ss_xg_flanger1_new },
	{ 0x4301, ss_xg_flanger2_new },
	{ 0x4308, ss_xg_flanger3_new },
	{ 0x4400, ss_xg_symphonic_new },
	{ 0x4500, ss_xg_rotary_speaker_new },
	{ 0x4600, ss_xg_tremolo_new },
	{ 0x4700, ss_xg_auto_pan_new },
	{ 0x4800, ss_xg_phaser1_new },
	{ 0x4808, ss_xg_phaser2_new },
	{ 0x4900, ss_xg_distortion_new },
	{ 0x4A00, ss_xg_overdrive_new },
	{ 0x4B00, ss_xg_amp_simulator_new },
	{ 0x4C00, ss_xg_three_band_eq_new },
	{ 0x4D00, ss_xg_two_band_eq_new },
	{ 0x4E00, ss_xg_auto_wah_new },
};
const size_t SS_XG_VARIATION_TYPE_COUNT = sizeof(SS_XG_VARIATION_TYPES) / sizeof(SS_XG_VARIATION_TYPES[0]);

const SS_XGEffectEntry SS_XG_INSERTION_TYPES[] = {
	{ 0x0000, ss_xg_thru_new },
	{ 0x0500, ss_xg_delay_lcr_new },
	{ 0x0600, ss_xg_delay_lr_new },
	{ 0x0700, ss_xg_echo_new },
	{ 0x0800, ss_xg_cross_delay_new },
	{ 0x0900, ss_xg_early_reflection1_new },
	{ 0x0901, ss_xg_early_reflection2_new },
	{ 0x0A00, ss_xg_gate_reverb_new },
	{ 0x0B00, ss_xg_reverse_gate_new },
	{ 0x1400, ss_xg_karaoke1_new },
	{ 0x1401, ss_xg_karaoke2_new },
	{ 0x1402, ss_xg_karaoke3_new },
	{ 0x4100, ss_xg_chorus1_new },
	{ 0x4101, ss_xg_chorus2_new },
	{ 0x4102, ss_xg_chorus3_new },
	{ 0x4108, ss_xg_chorus4_new },
	{ 0x4200, ss_xg_celeste1_new },
	{ 0x4201, ss_xg_celeste2_new },
	{ 0x4202, ss_xg_celeste3_new },
	{ 0x4208, ss_xg_celeste4_new },
	{ 0x4300, ss_xg_flanger1_new },
	{ 0x4301, ss_xg_flanger2_new },
	{ 0x4308, ss_xg_flanger3_new },
	{ 0x4400, ss_xg_symphonic_new },
	{ 0x4500, ss_xg_rotary_speaker_new },
	{ 0x4600, ss_xg_tremolo_new },
	{ 0x4700, ss_xg_auto_pan_new },
	{ 0x4800, ss_xg_phaser1_new },
	{ 0x4808, ss_xg_phaser2_new },
	{ 0x4900, ss_xg_distortion_new },
	{ 0x4A00, ss_xg_overdrive_new },
	{ 0x4B00, ss_xg_amp_simulator_new },
	{ 0x4C00, ss_xg_three_band_eq_new },
	{ 0x4D00, ss_xg_two_band_eq_new },
	{ 0x4E00, ss_xg_auto_wah_new },
};
const size_t SS_XG_INSERTION_TYPE_COUNT = sizeof(SS_XG_INSERTION_TYPES) / sizeof(SS_XG_INSERTION_TYPES[0]);
