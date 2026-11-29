/*
 * conversion.h
 * The SC-88Pro conversion table accessors: value/column reads, the hardware
 * LFO rate quantization, and the modulation-depth curve. Port of upstream
 * effects/gs/implementation/dsp/conversion.ts.
 */
#ifndef SS_GS_DSP_CONVERSION_H
#define SS_GS_DSP_CONVERSION_H

/* The SC-88Pro conversion table columns. */
enum {
	SS_EFX_COL_PRE_DLY = 0, SS_EFX_COL_DLY1, SS_EFX_COL_DLY2, SS_EFX_COL_DLY3,
	SS_EFX_COL_DLY4, SS_EFX_COL_RATE1, SS_EFX_COL_RATE2, SS_EFX_COL_HF,
	SS_EFX_COL_CUT, SS_EFX_COL_EQ, SS_EFX_COL_LPF, SS_EFX_COL_MAN,
	SS_EFX_COL_AZIM, SS_EFX_COL_ACCL
};
double ss_efx_conversion(int value, int column);
double ss_efx_lfo_rate(double hz);       /* quantize to the hardware phase step */
double ss_efx_rate1(int value);          /* Rate1 column, 0.05-10 Hz */
double ss_efx_rate2(int value);          /* Rate2 column, 0.05-6.4 Hz */
double ss_efx_modulation_depth(int value); /* chorus swing in ms */
double ss_efx_pre_delay(int value);        /* PreDly column, whole 32 kHz samples */
double ss_efx_cutoff(int value);           /* Cut column, a tone filter corner in Hz */
double ss_efx_chorus_phase(int value);     /* 2 degrees per step, up to 180 */
/* The flangers' and delays' feedback: -98 to +98 % in 2 % steps from 15 to
 * 113, as a loop gain (98 % is 124/128). */
double ss_efx_feedback_gain(int value);
double ss_efx_resonance_gain(int value); /* RESONANCES[value] / 128 */
/* The Dly1 and Dly2 columns: 200 to 1000 ms (the tap delays stop at 115, Time
 * Ctrl Delay scales the read by 127/128). */
double ss_efx_delay1(int value);
double ss_efx_delay2(int value);
/* The Dly3 column: 0 to 500 ms, whole 32 kHz samples rounded down, at least
 * one sample. */
double ss_efx_delay3(int value);
/* The Dly4 column: 0 to 635 ms (the multis). */
double ss_efx_delay4(int value);
/* The HF column: the delays' HF damp corner in Hz, infinite for Bypass
 * (120-127). */
double ss_efx_hf_damp(int value);
/* The Reverb's time: the gain of each pass through a tank, linear from 0 to
 * 0.742 (no conversion table column). */
double ss_efx_reverb_time(int value);
/* The pitch shifters: coarse (40-76 semitones over 64) plus fine (14-114 in
 * 2 cent steps) as a ratio, with the cents clamped to -2400..1200. */
double ss_efx_pitch_ratio(int coarse, int fine);
/* The pitch shifter's window in ms: 512 / speed, the speeds 8, 6, 4, 3, 2 by
 * mode (64, 85.33, 128, 170.67, 256). */
double ss_efx_pitch_window(int mode);
/* Keyboard Multi's ring carrier: the MIDI-style note frequency of the
 * parameter, quantized to the hardware's 16-bit phase accumulator at
 * 16 kHz. */
double ss_efx_ring_frequency(int value);
/* Fb P.Shifter's own feedback: the same -98..98 % law, negative for a value
 * under 64 (the loop alternates sign below 0). */
double ss_efx_pitch_feedback_gain(int value);
/* The Azim column: the 3D azimuth, L180 (-180) to R168 in 12 degree steps. */
double ss_efx_azimuth(int value);
/* Time Ctrl Delay's acceleration: the time constant of its delay's slew
 * toward its target, 8.192 s (0) to 32 ms (127). */
double ss_efx_slew_time(int value);

/* One 32 kHz sample in ms, the shared stage's step between the left and the
 * right side. */
#define SS_EFX_STEP_MS (1.0 / 32.0)
/* A bound on the swing of the modulation depth (12.4 ms at depth 127), in ms,
 * for sizing the lines. */
#define SS_EFX_SWING_MS 12.5

#endif /* SS_GS_DSP_CONVERSION_H */
