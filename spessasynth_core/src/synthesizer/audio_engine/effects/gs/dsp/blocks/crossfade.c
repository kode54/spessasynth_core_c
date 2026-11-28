/*
 * crossfade.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/crossfade.ts.
 */
#include "crossfade.h"

/* How long a delay change crossfades from the old reads to the new ones. */
#define FADE_SECONDS 0.01

void ss_gs_crossfade_init(SS_GSCrossfade *c, double sample_rate) {
	c->gain = 1;
	c->step = 1 / (FADE_SECONDS * sample_rate);
	c->active = false;
	c->pending = false;
	c->immediate = true;
}
void ss_gs_crossfade_request(SS_GSCrossfade *c) { c->pending = true; }
bool ss_gs_crossfade_tick(SS_GSCrossfade *c) {
	bool take = false;
	if(c->active) {
		c->gain += c->step;
		if(c->gain >= 1) {
			c->gain = 1;
			c->active = false;
		}
	} else if(c->pending) {
		c->pending = false;
		take = true;
		if(!c->immediate) {
			c->active = true;
			c->gain = 0;
		}
	}
	c->immediate = false;
	return take;
}
void ss_gs_crossfade_clear(SS_GSCrossfade *c) {
	c->gain = 1;
	c->active = false;
	c->immediate = true;
}
