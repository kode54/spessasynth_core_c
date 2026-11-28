/*
 * first_order_filter.h
 * A bilinear first-order section y = b0 x + b1 x[n-1] + a1 y[n-1], with the
 * analog-form designs the GS effects use. Port of upstream
 * effects/gs/implementation/dsp/blocks/first_order_filter.ts.
 */
#ifndef SS_GS_BLOCKS_FIRST_ORDER_FILTER_H
#define SS_GS_BLOCKS_FIRST_ORDER_FILTER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The DC blocker corner every GS effect input runs through. */
#define SS_GS_DC_BLOCKER_HZ 19.88
/* Denormal flush level for every GS filter state. */
#define SS_GS_FLUSH 1e-30

typedef struct { double b0, b1, a1, x1, y1, sr; } SS_GSFirstOrder;

void ss_gs_fo_init(SS_GSFirstOrder *f, double sr);
void ss_gs_fo_set(SS_GSFirstOrder *f, double b0, double b1, double a1);
void ss_gs_fo_off(SS_GSFirstOrder *f);
/* Bilinear prewarp, clamped below Nyquist; shared by the block filters. */
double ss_gs_fo_prewarp(double freq, double sr);
void ss_gs_fo_highpass(SS_GSFirstOrder *f, double freq);
void ss_gs_fo_highpass_gain(SS_GSFirstOrder *f, double freq, double gain);
void ss_gs_fo_lowpass(SS_GSFirstOrder *f, double freq, double gain);
/* The choruses' and flangers' tone filter: the hardware's byte-coefficient
 * one-pole, whose rounded pole moves the corner off the requested one. */
void ss_gs_fo_tone(SS_GSFirstOrder *f, bool high_pass, double frequency, double gain);
void ss_gs_fo_gain(SS_GSFirstOrder *f, double gain);
/* The delays' HF damp from its -3 dB corner: the hardware's one-pole at
 * 32 kHz, inverse-bilinear so it stays exact at other rates. */
void ss_gs_fo_damp(SS_GSFirstOrder *f, double frequency);
void ss_gs_fo_damp_pole(SS_GSFirstOrder *f, double pole);
/* H(s) = gain (s + scale) / (s + gain*scale), bilinear at the host rate. */
void ss_gs_fo_analog(SS_GSFirstOrder *f, double gain, double scale, double product);
/* H(s) = k (s + zero) / (s + pole); both corners prewarped in Hz, a negative
 * zero is a right-half-plane zero, k is the gain at Nyquist. */
void ss_gs_fo_pole_zero(SS_GSFirstOrder *f, double zeroHz, double poleHz, double k);
void ss_gs_fo_low_shelf(SS_GSFirstOrder *f, double freq, double gainDb);
void ss_gs_fo_high_shelf(SS_GSFirstOrder *f, double freq, double gainDb);
float ss_gs_fo_process(SS_GSFirstOrder *f, float x);
void ss_gs_fo_clear(SS_GSFirstOrder *f);

#endif /* SS_GS_BLOCKS_FIRST_ORDER_FILTER_H */
