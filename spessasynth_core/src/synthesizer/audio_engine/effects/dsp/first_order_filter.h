/*
 * first_order_filter.h
 * The vendor-neutral bilinear first-order section y = b0 x + b1 x[n-1] + a1 y[n-1],
 * with the analog-form designs the GS and XG effects share. Takes a reference rate
 * so the same section serves the 32 kHz Sound Canvas and the 44.1 kHz MU2000.
 * Port of upstream effects/dsp/first_order_filter.ts.
 */
#ifndef SS_DSP_FIRST_ORDER_FILTER_H
#define SS_DSP_FIRST_ORDER_FILTER_H

/* Recursive states under this are flushed to zero (-600 dB): a one-pole decay
 * otherwise ends on a subnormal fixed point, and subnormal arithmetic is slow. */
#define SS_DSP_FLUSH 1e-30

typedef struct { double b0, b1, a1, x1, y1, sr; } SS_DSPFirstOrder;

void ss_dsp_fo_init(SS_DSPFirstOrder *f, double sr);
void ss_dsp_fo_set(SS_DSPFirstOrder *f, double b0, double b1, double a1);
void ss_dsp_fo_off(SS_DSPFirstOrder *f);

/* The prewarped analog frequency of a corner, normalized to 2 fs; held below 0.49 fs. */
double ss_dsp_prewarp(double frequency, double sampleRate);
/* The host-rate corner that keeps the analog prototype of a filter designed at referenceRate. */
double ss_dsp_prototype_corner(double frequency, double sampleRate, double referenceRate);
/* The all-pass coefficient a of (z^-1 - a)/(1 - a z^-1) delaying low frequencies like a
 * reference-rate all-pass with the given 1 - a; scale is referenceRate / hostRate. */
double ss_dsp_allpass_coefficient(double oneMinusA, double scale);

void ss_dsp_fo_lowpass(SS_DSPFirstOrder *f, double frequency, double gain);
void ss_dsp_fo_highpass(SS_DSPFirstOrder *f, double frequency, double gain);
/* The hardware's one-pole low pass without a zero, inverse-bilinear so it is exact at referenceRate. */
void ss_dsp_fo_damp(SS_DSPFirstOrder *f, double frequency, double referenceRate);
void ss_dsp_fo_damp_pole(SS_DSPFirstOrder *f, double pole, double referenceRate);
void ss_dsp_fo_gain(SS_DSPFirstOrder *f, double gain);
void ss_dsp_fo_low_shelf(SS_DSPFirstOrder *f, double frequency, double gainDb);
void ss_dsp_fo_high_shelf(SS_DSPFirstOrder *f, double frequency, double gainDb);
/* The Yamaha plateau shelves: the frequency is the corner at the edge of the band. */
void ss_dsp_fo_low_shelf_plateau(SS_DSPFirstOrder *f, double frequency, double gainDb);
void ss_dsp_fo_high_shelf_plateau(SS_DSPFirstOrder *f, double frequency, double gainDb);
/* H(s) = k (s + zero)/(s + pole), both corners prewarped in Hz; k is the gain at Nyquist. */
void ss_dsp_fo_pole_zero(SS_DSPFirstOrder *f, double zeroHz, double poleHz, double k);
/* H(s) = k (s + zero)/(s + pole) with frequencies already normalized to 2 fs. */
void ss_dsp_fo_analog(SS_DSPFirstOrder *f, double k, double zero, double pole);
double ss_dsp_fo_process(SS_DSPFirstOrder *f, double x);
void ss_dsp_fo_clear(SS_DSPFirstOrder *f);

#endif /* SS_DSP_FIRST_ORDER_FILTER_H */
