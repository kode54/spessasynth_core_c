/*
 * modulator_curve.h
 * SFe 4.0 modulator source curves: center-max source value mapping (§7.2),
 * the four built-in curves precomputed over 0..16384, and custom curves
 * (piecewise linear, curve type 4). Port of upstream modulator_curve.ts and
 * custom_curve.ts.
 */
#ifndef SS_MODULATOR_CURVE_H
#define SS_MODULATOR_CURVE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Center-max source values (SFe 4.0 §7.2): 64/8192 map exactly to the center
 * (8192) and 127/16383 exactly to the end (16384). */
uint16_t ss_source_value_7bit(int v);
uint16_t ss_source_value_14bit(int w);

/* Built-in curve output for a source value x in 0..16384.
 * transform: (bipolar ? 2 : 0) | (negative ? 1 : 0).
 * curve_type: 0 linear, 1 concave, 2 convex, 3 switch. Unknown types give 0. */
float ss_modcurve_sfe_value(int transform, int curve_type, int x);

/* A custom curve point: x is the source value (0..16384), y the output
 * (0..16384). Points ordered by x; at a vertical step the last wins. */
typedef struct {
	int x;
	int y;
} SS_CurvePoint;

typedef struct SS_CustomCurve {
	const SS_CurvePoint *points;
	size_t count;
} SS_CustomCurve;

/* Custom curve output for source value raw in 0..16384. */
float ss_custom_curve_value(const SS_CustomCurve *c, int raw,
                            bool is_bipolar, bool is_negative);

#ifdef __cplusplus
}
#endif

#endif /* SS_MODULATOR_CURVE_H */