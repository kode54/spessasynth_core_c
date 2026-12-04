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

const SS_XGEffectEntry SS_XG_REVERB_TYPES[] = {
	{ 0x0000, ss_xg_no_effect_new },
	{ 0x4000, ss_xg_thru_new },
};
const size_t SS_XG_REVERB_TYPE_COUNT = sizeof(SS_XG_REVERB_TYPES) / sizeof(SS_XG_REVERB_TYPES[0]);

const SS_XGEffectEntry SS_XG_CHORUS_TYPES[] = {
	{ 0x0000, ss_xg_no_effect_new },
	{ 0x4000, ss_xg_thru_new },
};
const size_t SS_XG_CHORUS_TYPE_COUNT = sizeof(SS_XG_CHORUS_TYPES) / sizeof(SS_XG_CHORUS_TYPES[0]);

const SS_XGEffectEntry SS_XG_VARIATION_TYPES[] = {
	{ 0x0000, ss_xg_no_effect_new },
	{ 0x4000, ss_xg_thru_new },
	{ 0x0500, ss_xg_delay_lcr_new },
	{ 0x0600, ss_xg_delay_lr_new },
	{ 0x0700, ss_xg_echo_new },
	{ 0x0800, ss_xg_cross_delay_new },
	{ 0x4C00, ss_xg_three_band_eq_new },
	{ 0x4D00, ss_xg_two_band_eq_new },
};
const size_t SS_XG_VARIATION_TYPE_COUNT = sizeof(SS_XG_VARIATION_TYPES) / sizeof(SS_XG_VARIATION_TYPES[0]);

const SS_XGEffectEntry SS_XG_INSERTION_TYPES[] = {
	{ 0x0000, ss_xg_thru_new },
	{ 0x0500, ss_xg_delay_lcr_new },
	{ 0x0600, ss_xg_delay_lr_new },
	{ 0x0700, ss_xg_echo_new },
	{ 0x0800, ss_xg_cross_delay_new },
	{ 0x4C00, ss_xg_three_band_eq_new },
	{ 0x4D00, ss_xg_two_band_eq_new },
};
const size_t SS_XG_INSERTION_TYPE_COUNT = sizeof(SS_XG_INSERTION_TYPES) / sizeof(SS_XG_INSERTION_TYPES[0]);
