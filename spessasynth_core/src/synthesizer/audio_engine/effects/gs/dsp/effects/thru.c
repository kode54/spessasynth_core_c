/**
 * thru.c
 * Thru (0x0000) — no-op insertion effect.
 *
 * Port of upstream effects/insertion/thru.ts.
 */

#include "../insertion_internal.h"
#include "../glue.h"

/* ═══════════════════════════════════════════════════════════════════════════
 * 1.  Thru (0x0000)
 * ═══════════════════════════════════════════════════════════════════════════ */

typedef struct {
	SS_InsertionProcessor base;
} SS_ThruFX;

static void thru_process(SS_InsertionProcessor *self,
                         const float *iL, const float *iR,
                         float *oL, float *oR,
                         float *oRev, float *oCho, float *oDel,
                         int start, int n) {
	double rev = self->send_level_to_reverb;
	double cho = self->send_level_to_chorus;
	double del = self->send_level_to_delay;
	/* Upstream GSThru is not a wire: it passes the input through the shared
	 * output stage at a fixed level of 127/128 — the hardware's -0.272 dB. */
	const double gain = SS_EFX_STAGE_GAIN * 127.0 / 128.0;
	for(int i = 0; i < n; i++) {
		const float sL = (float)((double)iL[i] * gain);
		const float sR = (float)((double)iR[i] * gain);
		oL[start + i] = (float)((double)oL[start + i] + sL);
		oR[start + i] = (float)((double)oR[start + i] + sR);
		double mono = (sL + sR) * 0.5;
		if(oRev) oRev[i] = (float)((double)oRev[i] + mono * rev);
		if(oCho) oCho[i] = (float)((double)oCho[i] + mono * cho);
		if(oDel) oDel[i] = (float)((double)oDel[i] + mono * del);
	}
}
static void thru_set_param(SS_InsertionProcessor *self, int p, int v) {
	(void)self;
	(void)p;
	(void)v;
}
static void thru_reset(SS_InsertionProcessor *self) {
	(void)self;
}
static void thru_free(SS_InsertionProcessor *self) {
	free(self);
}

SS_InsertionProcessor *ss_insertion_thru_create(uint32_t type, uint32_t sample_rate,
                                uint32_t max_buf_size) {
	(void)sample_rate;
	(void)max_buf_size;
	SS_ThruFX *e = (SS_ThruFX *)calloc(1, sizeof(SS_ThruFX));
	if(!e) return NULL;
	e->base.type = type;
	/* Upstream block default: raw level 40, normalized (40/128)*2. */
	e->base.send_level_to_reverb = 40.0 / 128.0 * 2.0;
	e->base.send_level_to_chorus = 0;
	e->base.send_level_to_delay = 0;
	e->base.process = thru_process;
	e->base.set_parameter = thru_set_param;
	e->base.reset = thru_reset;
	e->base.free = thru_free;
	return &e->base;
}
