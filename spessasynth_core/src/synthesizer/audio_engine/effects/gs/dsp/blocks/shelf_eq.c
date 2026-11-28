/*
 * shelf_eq.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/shelf_eq.ts.
 */
#include "shelf_eq.h"

void ss_efx_shelf_eq_init(SS_EFXShelfEQ *s, double sr) {
	ss_gs_fo_init(&s->low, sr);
	ss_gs_fo_init(&s->high, sr);
}

void ss_efx_shelf_eq_set_low(SS_EFXShelfEQ *s, double freq, double gain_db) {
	ss_gs_fo_low_shelf(&s->low, freq, gain_db);
}

void ss_efx_shelf_eq_set_high(SS_EFXShelfEQ *s, double freq, double gain_db) {
	ss_gs_fo_high_shelf(&s->high, freq, gain_db);
}

double ss_efx_shelf_eq_process(SS_EFXShelfEQ *s, double x) {
	x = ss_gs_fo_process(&s->low, (float)x);
	return (double)ss_gs_fo_process(&s->high, (float)x);
}

void ss_efx_shelf_eq_clear(SS_EFXShelfEQ *s) {
	ss_gs_fo_clear(&s->low);
	ss_gs_fo_clear(&s->high);
}
