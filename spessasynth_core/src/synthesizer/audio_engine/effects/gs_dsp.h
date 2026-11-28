/*
 * gs_dsp.h
 * Shared DSP blocks for the Sound Canvas GS effects (port of upstream
 * effects/gs/implementation/dsp/blocks): a delay line with whole and linear
 * reads, a bilinear first-order section, the system-effect send input
 * (DC blocker + PRE-LPF), and the ramp LFO.
 */
#ifndef SS_GS_DSP_H
#define SS_GS_DSP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SS_GS_HARDWARE_RATE 32000.0
#define SS_GS_LEVEL_UNITY 64.0
#define SS_GS_GAIN_SCALE 128.0

/* A delay line in samples (power-of-two buffer). Write one sample, then read
 * any delay up to the length it was made with. A delay of 0 reads the sample
 * just written. */
typedef struct { float *buf; unsigned mask, pos; } SS_GSDelay;

void ss_gs_delay_init(SS_GSDelay *d, unsigned maxDelay);
void ss_gs_delay_free(SS_GSDelay *d);
void ss_gs_delay_write(SS_GSDelay *d, float x);
float ss_gs_delay_read(const SS_GSDelay *d, unsigned delay);
float ss_gs_delay_read_linear(const SS_GSDelay *d, double delay);
void ss_gs_delay_clear(SS_GSDelay *d);

/* A first order section y = b0 x + b1 x[n-1] + a1 y[n-1], bilinear design. */
typedef struct { double b0, b1, a1, x1, y1, sr; } SS_GSFirstOrder;

void ss_gs_fo_init(SS_GSFirstOrder *f, double sr);
void ss_gs_fo_set(SS_GSFirstOrder *f, double b0, double b1, double a1);
void ss_gs_fo_off(SS_GSFirstOrder *f);
void ss_gs_fo_highpass(SS_GSFirstOrder *f, double freq);
void ss_gs_fo_highpass_gain(SS_GSFirstOrder *f, double freq, double gain);
void ss_gs_fo_lowpass(SS_GSFirstOrder *f, double freq, double gain);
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

/* The system effects' input: a DC blocker then the PRE-LPF. */
typedef struct { SS_GSFirstOrder dc, lp; } SS_GSSend;

void ss_gs_send_init(SS_GSSend *s, double sr);
void ss_gs_send_pre_lp(SS_GSSend *s, int value);
float ss_gs_send_process(SS_GSSend *s, float x);
void ss_gs_send_clear(SS_GSSend *s);

/* The ramp LFO: phase -1..1 per cycle; the triangle is its absolute value. */
typedef struct { double phase, increment, sr; } SS_GSLfo;

void ss_gs_lfo_init(SS_GSLfo *l, double sr);
void ss_gs_lfo_set_rate(SS_GSLfo *l, double hz);
double ss_gs_lfo_process(SS_GSLfo *l);
void ss_gs_lfo_clear(SS_GSLfo *l);

#endif /* SS_GS_DSP_H */