/*
 * conversion.h
 * The XG parameter laws: what a parameter value means in physical units (Hz, dB,
 * seconds, gains, delays in whole 44.1 kHz samples like the MU2000's), one section
 * per family. Port of upstream effects/xg/implementation/dsp/conversion.ts.
 */
#ifndef SS_XG_DSP_CONVERSION_H
#define SS_XG_DSP_CONVERSION_H

#include "enums.h"

/* The rate the XG delay programs count in (MU2000 / S-YXG50). */
#define SS_XG_GRID_RATE 44100.0
/* Where the MU2000 starts an LFO when a type loads (a quarter cycle). */
#define SS_XG_LFO_START 0.5
/* The gain of a tap against its line (+2.96 dB) in the chorus/rotary/tremolo law. */
#define SS_XG_MODULATION_TAP_LEVEL (45.0 / 32)
/* The longest delay offset in 44.1 kHz samples (50 ms) = offsetSamples(127). */
#define SS_XG_LONGEST_OFFSET 2204

/* EQ */
double ss_xg_eq_frequency(int index);
double ss_xg_eq_gain(int value);
double ss_xg_eq_q(int width);

/* Delays */
int ss_xg_delay_samples(int value);
double ss_xg_feedback_gain(int value);
double ss_xg_high_damp_weight(int value);
double ss_xg_level_gain(int value);

/* LFO and modulation */
double ss_xg_lfo_frequency(int value);
int ss_xg_offset_samples(int value);
int ss_xg_chorus_sweep(int value);
int ss_xg_flanger_sweep(int value);
double ss_xg_chorus_feedback(int value);
int ss_xg_pitch_sweep(int value);
int ss_xg_symphonic_slow_sweep(int value);
int ss_xg_symphonic_fast_sweep(int value);
double ss_xg_phase_lead(int value);
double ss_xg_phaser_sweep(double position);
double ss_xg_wah_cutoff(double value);

/* Space */
int ss_xg_initial_delay(int value);
int ss_xg_karaoke_delay(int value);
double ss_xg_high_damp_corner(int value, double sampleRate);
double ss_xg_reverb_time(int value);
double ss_xg_room_reverb_time(int value, SS_XGRoomDecay decay);
int ss_xg_room_line(int index);
int ss_xg_room_tap(int index);
int ss_xg_room_scaled(int samples, int size);
double ss_xg_reflection_gain(double index);
extern const int SS_XG_DIFFUSION_SPREAD[11];
extern const int SS_XG_CROSS_DELAYS[11];
extern const int SS_XG_LIVENESS_SHIFTS[11];

/* Drive */
double ss_xg_drive_gain(int value);
double ss_xg_drive_compensation(int value);
double ss_xg_edge_factor(int value);

#endif /* SS_XG_DSP_CONVERSION_H */
