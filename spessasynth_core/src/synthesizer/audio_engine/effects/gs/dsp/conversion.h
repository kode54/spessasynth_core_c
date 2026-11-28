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
double ss_efx_resonance_gain(int value); /* RESONANCES[value] / 128 */

#endif /* SS_GS_DSP_CONVERSION_H */
