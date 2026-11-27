/*
 * efx_dsp.h
 * Shared DSP for the GS insertion (EFX) types: a bilinear biquad, the shared
 * gain laws (level/pan/balance/stage), and the Sound Canvas peaking bands.
 * Port of upstream effects/gs/implementation/dsp/{glue,peaking_table}.ts and
 * blocks/{biquad,peaking_band}.ts.
 */
#ifndef SS_EFX_DSP_H
#define SS_EFX_DSP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The shared output stage: three 127/128 gains. */
#define SS_EFX_STAGE_GAIN ((127.0 / 128.0) * (127.0 / 128.0) * (127.0 / 128.0))

/* A second order section, bilinear, transposed direct form II. */
typedef struct {
	double b0, b1, b2, a1, a2, s1, s2, sr;
} SS_EFXBiquad;

void ss_efx_biquad_init(SS_EFXBiquad *b, double sr);
void ss_efx_biquad_off(SS_EFXBiquad *b);
void ss_efx_biquad_peaking(SS_EFXBiquad *b, double freq, double q, double gainDb);
void ss_efx_biquad_pole_zero(SS_EFXBiquad *b, double pole, double poleQ, double zero, double zeroQ);
void ss_efx_biquad_analog(SS_EFXBiquad *b, double n2, double n1, double n0, double d2, double d1, double d0);
double ss_efx_biquad_process(SS_EFXBiquad *b, double x);
void ss_efx_biquad_clear(SS_EFXBiquad *b);

/* A constant-Q peaking band of the hardware EQs. */
typedef struct { SS_EFXBiquad biquad; } SS_EFXPeaking;

void ss_efx_peaking_init(SS_EFXPeaking *p, double sr);
void ss_efx_peaking_set(SS_EFXPeaking *p, double freq, double lowerEdge, double gainDb);
void ss_efx_peaking_entry(SS_EFXPeaking *p, int table, int q, int gain);
void ss_efx_peaking_parameters(SS_EFXPeaking *p, int frequency, int q, int gain);
double ss_efx_peaking_process(SS_EFXPeaking *p, double x);
void ss_efx_peaking_clear(SS_EFXPeaking *p);

/* The shared gain laws. */
double ss_efx_level_gain(int level);     /* LEVEL_TABLE[level] / 128 */
double ss_efx_shelf_gain(int value);     /* clamp(value - 64, -12, 12) dB */
int ss_efx_peaking_gain(int value);      /* clamp(value - 0x34, 0, 24) */

#endif /* SS_EFX_DSP_H */