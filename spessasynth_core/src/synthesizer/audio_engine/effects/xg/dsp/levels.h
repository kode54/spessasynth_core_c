/*
 * levels.h
 * The XG level conventions: the input level of clipping types and the Dry/Wet laws.
 * Port of upstream effects/xg/implementation/dsp/levels.ts.
 */
#ifndef SS_XG_DSP_LEVELS_H
#define SS_XG_DSP_LEVELS_H

#include "enums.h"

/* How loud the MU2000 feeds a part into an effect vs its dry signal (+6 dB); only clipping types need it. */
#define SS_XG_INPUT_LEVEL 2

double ss_xg_balance_dry(int value);
double ss_xg_balance_wet(int value);
/* The dry/wet gains in the insertion connection (none: 0 dry / 1 wet, the effect alone). */
double ss_xg_dry_gain(SS_XGMixLaw law, int value);
double ss_xg_wet_gain(SS_XGMixLaw law, int value);

#endif /* SS_XG_DSP_LEVELS_H */
