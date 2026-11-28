/*
 * glue.h
 * The gain laws every GS effect shares: the shared output stage, level, pan,
 * shelf and peaking gains. Port of upstream
 * effects/gs/implementation/dsp/glue.ts.
 */
#ifndef SS_GS_DSP_GLUE_H
#define SS_GS_DSP_GLUE_H

/* The shared output stage: three 127/128 gains. */
#define SS_EFX_STAGE_GAIN ((127.0 / 128.0) * (127.0 / 128.0) * (127.0 / 128.0))
#define SS_EFX_STAGE_INPUT (127.0 / 256.0)
#define SS_EFX_STAGE_OUTPUT (SS_EFX_STAGE_GAIN / SS_EFX_STAGE_INPUT)
#define SS_EFX_MONO_INPUT (SS_EFX_STAGE_INPUT * 127.0 / 128.0)
/* The gain of an input into a delay line (a line's feedback joins after it). */
#define SS_EFX_LINE_INPUT (127.0 / 128.0)
/* The limits a saturating program clips its input and output stages to. */
#define SS_EFX_SATURATED_INPUT (64.0 / 127.0)
#define SS_EFX_SATURATED_OUTPUT (127.0 / 256.0)

/* The saturating programs (Compressor, Limiter, Lo-Fi) clip every operation
 * like a fixed-point DSP.  Hot path: inline. */
static inline double ss_efx_saturate(double x) {
	if(x > 1.0) return 1.0;
	if(x < -1.0) return -1.0;
	return x;
}
static inline double ss_efx_saturate_at(double x, double limit) {
	if(x > limit) return limit;
	if(x < -limit) return -limit;
	return x;
}

double ss_efx_pan_left(int pan);   /* PAN_TABLE[pan] / 128 */
double ss_efx_pan_right(int pan);  /* PAN_TABLE[127 - pan] / 128 */
double ss_efx_level_gain(int level);     /* LEVEL_TABLE[level] / 128 */
double ss_efx_shelf_gain(int value);     /* clamp(value - 64, -12, 12) dB */
int ss_efx_peaking_gain(int value);      /* clamp(value - 0x34, 0, 24) */
/* The balance of the stereo types: wet silent up to 14 and full from 64, dry
 * full up to 64 and silent from 114 (both a byte, rounded down). */
double ss_efx_balance_wet(int balance);
double ss_efx_balance_dry(int balance);

#endif /* SS_GS_DSP_GLUE_H */
