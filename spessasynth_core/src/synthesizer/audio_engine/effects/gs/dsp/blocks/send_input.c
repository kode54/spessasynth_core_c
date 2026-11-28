/*
 * send_input.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/send_input.ts.
 */
#include "send_input.h"

void ss_gs_send_init(SS_GSSend *s, double sr) {
	ss_gs_fo_init(&s->dc, sr);
	ss_gs_fo_highpass(&s->dc, SS_GS_DC_BLOCKER_HZ);
	ss_gs_fo_init(&s->lp, sr);
	ss_gs_fo_off(&s->lp);
}
void ss_gs_send_pre_lp(SS_GSSend *s, int value) {
	if(value <= 0) ss_gs_fo_off(&s->lp);
	else ss_gs_fo_damp_pole(&s->lp, (double)(value < 7 ? value : 7) / 8.0);
}
float ss_gs_send_process(SS_GSSend *s, float x) {
	return ss_gs_fo_process(&s->lp, ss_gs_fo_process(&s->dc, x));
}
void ss_gs_send_clear(SS_GSSend *s) { ss_gs_fo_clear(&s->dc); ss_gs_fo_clear(&s->lp); }
