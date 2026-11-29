/*
 * ring_modulator.h
 * The ring modulator of Keyboard Multi: one sine carrier (the hardware's
 * parabolic one) that the effect multiplies the signal with. SC-VA adds the
 * octave to the carrier, the hardware does not. Call process once per sample,
 * then read carrier. Port of upstream
 * effects/gs/implementation/dsp/blocks/ring_modulator.ts.
 */
#ifndef SS_GS_BLOCKS_RING_MODULATOR_H
#define SS_GS_BLOCKS_RING_MODULATOR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lfo.h"

typedef struct {
	/* The carrier of this sample, -1 to 1. */
	double carrier;
	SS_GSLfo lfo;
	double sampleRate, frequency, startDelay;
	bool pending;
} SS_EFXRingMod;

void ss_efx_ring_mod_init(SS_EFXRingMod *m, double sr);
/** @param hz The carrier frequency. */
void ss_efx_ring_mod_set_frequency(SS_EFXRingMod *m, double hz);
/** Starts the carrier later after a clear, so it lines up with a delayed
 *  signal. @param samples how much later, in host samples (fractions too). */
void ss_efx_ring_mod_set_start_delay(SS_EFXRingMod *m, double samples);
void ss_efx_ring_mod_process(SS_EFXRingMod *m);
void ss_efx_ring_mod_clear(SS_EFXRingMod *m);

#endif /* SS_GS_BLOCKS_RING_MODULATOR_H */
