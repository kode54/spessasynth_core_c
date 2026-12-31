/*
 * modulator_curve.c
 * Port of upstream modulator_curve.ts and custom_curve.ts (SFe 4.0).
 */
#include <math.h>

#include "modulator_curve.h"

#define RES 16384

uint16_t ss_source_value_7bit(int v) {
	if(v < 0) v = 0;
	if(v > 127) v = 127;
	if(v <= 64) return (uint16_t)(v * 128);
	return (uint16_t)(8192 + (int)((8192.0 * (v - 64)) / 63.0 + 0.5));
}

uint16_t ss_source_value_14bit(int w) {
	if(w < 0) w = 0;
	if(w > 16383) w = 16383;
	if(w <= 8192) return (uint16_t)w;
	return (uint16_t)(8192 + (int)((8192.0 * (w - 8192)) / 8191.0 + 0.5));
}

/* Concave/convex base curves, the FluidSynth gen_conv.c equation. */
static float concave[RES + 1];
static float convex[RES + 1];
static bool curves_initialized = false;

void ss_modcurve_sfe_init(void) {
	if(curves_initialized) return;
	concave[0] = 0;
	concave[RES] = 1;
	convex[0] = 0;
	convex[RES] = 1;
	for(int i = 1; i < RES; i++) {
		/* Made for a 128-entry table; at this resolution it goes above 1
		 * near the ends, so clamp it. */
		double x = (-400.0 / 960.0) * log10((double)i / (double)RES);
		if(x > 1.0) x = 1.0;
		convex[i] = (float)(1.0 - x);
		concave[RES - i] = (float)x;
	}
	curves_initialized = true;
}

float ss_modcurve_sfe_value(int transform, int curve_type, int x) {
	if(x < 0) x = 0;
	if(x > RES) x = RES;
	const bool is_bipolar = (transform & 2) != 0;
	const bool is_negative = (transform & 1) != 0;

	if(curve_type == 3) {
		/* Switch: on after half the maximum, so the center (8192, CC 64) is
		 * already on; the negative direction is the exact opposite. */
		const bool on = (x >= RES / 2) != is_negative;
		const double o = on ? 1.0 : 0.0;
		return (float)(is_bipolar ? o * 2.0 - 1.0 : o);
	}

	double value = (double)x / (double)RES;
	if(is_negative) value = 1.0 - value;

	switch(curve_type) {
		case 0: /* linear */
			return (float)(is_bipolar ? value * 2.0 - 1.0 : value);
		case 1: /* concave */
		case 2: { /* convex */
			ss_modcurve_sfe_init();
			const float *base = curve_type == 1 ? concave : convex;
			if(is_bipolar) {
				value = value * 2.0 - 1.0;
				if(value < 0)
					return (float)(-base[(int)(value * -(double)RES)]);
			}
			return base[(int)(value * (double)RES)];
		}
		default:
			return 0;
	}
}

/* The interpolated y at x; at a vertical step the last point with that x wins. */
static double custom_get_y(const SS_CustomCurve *c, int x) {
	const SS_CurvePoint *p = c->points;
	const size_t last = c->count - 1;
	size_t i = 0;
	while(i < last && p[i + 1].x <= x) i++;
	if(c->count == 0) return 0;
	if(p[0].x > x) return p[0].y;
	if(i == last) return p[last].y;
	const double ay = p[i].y;
	return ay + ((p[i + 1].y - ay) * (x - p[i].x)) / (double)(p[i + 1].x - p[i].x);
}

float ss_custom_curve_value(const SS_CustomCurve *c, int raw,
                            bool is_bipolar, bool is_negative) {
	if(!c || c->count < 2) return 0;
	int x = is_negative ? RES - raw : raw;
	if(x < 0) x = 0;
	if(x > RES) x = RES;
	const double y = custom_get_y(c, x);
	return (float)(is_bipolar ? (y - 8192.0) / 8192.0 : y / (double)RES);
}