/*
 * peaking_band.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/peaking_band.ts.
 */
#include "peaking_band.h"
#include "first_order_filter.h"
#include "../glue.h"
#include "../peaking_table.h"

void ss_efx_peaking_init(SS_EFXPeaking *p, double sr) {
	ss_efx_biquad_init(&p->biquad, sr);
}
void ss_efx_peaking_set(SS_EFXPeaking *p, double freq, double lowerEdge, double gainDb) {
	const double t = ss_gs_fo_prewarp(freq, p->biquad.sr);
	const double edge = ss_gs_fo_prewarp(lowerEdge, p->biquad.sr);
	ss_efx_biquad_peaking(&p->biquad, freq, t / ((t * t) / edge - edge), gainDb);
}
void ss_efx_peaking_entry(SS_EFXPeaking *p, int table, int q, int gain) {
	const int e = ((table * 5 + q) * 25 + gain) * 3;
	ss_efx_peaking_set(p, PEAKING_TABLE[e], PEAKING_TABLE[e + 1], PEAKING_TABLE[e + 2]);
}
void ss_efx_peaking_parameters(SS_EFXPeaking *p, int frequency, int q, int gain) {
	ss_efx_peaking_entry(p, frequency >> 3, q, ss_efx_peaking_gain(gain));
}
double ss_efx_peaking_process(SS_EFXPeaking *p, double x) {
	return ss_efx_biquad_process(&p->biquad, x);
}
void ss_efx_peaking_clear(SS_EFXPeaking *p) { ss_efx_biquad_clear(&p->biquad); }
