/*
 * levels.c
 * Port of upstream effects/xg/implementation/dsp/levels.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>

#include "levels.h"

double ss_xg_balance_dry(int value) {
	return value > 64 ? pow((127 - value) / 63.0, 2) : 1;
}
double ss_xg_balance_wet(int value) {
	return value < 64 ? pow((fmax(1, value) - 1) / 63.0, 2) : 1;
}
double ss_xg_dry_gain(SS_XGMixLaw law, int value) {
	switch(law) {
		case SS_XG_MIX_BALANCE: return ss_xg_balance_dry(value);
		case SS_XG_MIX_EQUAL_POWER: return cos((M_PI / 2) * ((fmax(1, value) - 1) / 126.0));
		default: return 0; /* none: the effect alone */
	}
}
double ss_xg_wet_gain(SS_XGMixLaw law, int value) {
	switch(law) {
		case SS_XG_MIX_BALANCE: return ss_xg_balance_wet(value);
		case SS_XG_MIX_EQUAL_POWER: return sin((M_PI / 2) * ((fmax(1, value) - 1) / 126.0));
		default: return 1; /* none */
	}
}
