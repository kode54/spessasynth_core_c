/*
 * rotary.h
 * The rotary speaker: a crossover splits the input into a horn line and a drum
 * line, each turned by its own rotor, picked up through Doppler reads and
 * fixed taps.  Call process once per sample, then read left/right.  Port of
 * upstream effects/gs/implementation/dsp/blocks/rotary.ts.
 */
#ifndef SS_GS_BLOCKS_ROTARY_H
#define SS_GS_BLOCKS_ROTARY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "biquad.h"
#include "delay_line.h"
#include "first_order_filter.h"

/* The horn crossover: the hardware's 32 kHz biquad b0 (1 - z^-1)^2 /
 * (1 - a1 z^-1 - a2 z^-2) taken back to the analog side, a second order high
 * pass at 2 kHz with a Q of 5 (+14 dB there) -- the SC-88Pro has that
 * resonance too. */
#define SS_GS_ROTARY_HORN_B0 0.926483154296875
#define SS_GS_ROTARY_HORN_A1 1.7796630859375
#define SS_GS_ROTARY_HORN_A2 -0.92626953125
/* The drum crossover: the hardware's one-pole low pass (pole 0.668, unity at
 * DC), also at 2 kHz. */
#define SS_GS_ROTARY_DRUM_POLE 0.66815185546875

/* The Doppler swing of the horn (a parabola over the turn) and of the drum (a
 * triangle), in 32 kHz samples. */
#define SS_GS_ROTARY_HORN_SWING 33.25
#define SS_GS_ROTARY_DRUM_SWING 20.0
/* The fixed taps in 32 kHz samples: the horn's one per microphone, the drum's
 * one per side. */
#define SS_GS_ROTARY_HORN_TAP_LEFT 123
#define SS_GS_ROTARY_HORN_TAP_RIGHT 901
#define SS_GS_ROTARY_DRUM_TAP_LEFT 328
#define SS_GS_ROTARY_DRUM_TAP_RIGHT 1188

typedef struct {
	/* This sample's outputs (the microphones). */
	double left, right;
	SS_GSDelay horn_line, drum_line;
	SS_GSFirstOrder dc_blocker, drum_crossover;
	SS_EFXBiquad horn_crossover;
	double sample_rate, step;
	/* The line gains (the high and low levels) and the horn's amplitude
	 * modulation (the Separation), rest being what that leaves unmodulated. */
	double horn_gain, drum_gain, depth, rest;
	/* Each rotor's rate in Hz, its target and how fast it ramps there. */
	double horn_target, drum_target, horn_speed, drum_speed, horn_ramp, drum_ramp;
	/* Rotor phase on [-1, 1), a turn being 2. */
	double horn_phase, drum_phase;
} SS_GSRotary;

void ss_gs_rotary_init(SS_GSRotary *r, double sample_rate);
void ss_gs_rotary_free(SS_GSRotary *r);
void ss_gs_rotary_set_rates(SS_GSRotary *r, double horn, double drum);
/** @param horn_seconds The horn rotor's ramp time constant. */
void ss_gs_rotary_set_acceleration(SS_GSRotary *r, double horn_seconds,
                                   double drum_seconds);
void ss_gs_rotary_set_levels(SS_GSRotary *r, double horn, double drum);
/** @param depth The horn's amplitude modulation, 0 to 127/128. */
void ss_gs_rotary_set_separation(SS_GSRotary *r, double depth);
/** Puts both rotors straight at their target rates, as after a type select. */
void ss_gs_rotary_settle(SS_GSRotary *r);
void ss_gs_rotary_process(SS_GSRotary *r, double x);
void ss_gs_rotary_clear(SS_GSRotary *r);

#endif /* SS_GS_BLOCKS_ROTARY_H */
