/*
 * phaser.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/phaser.ts.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "phaser.h"
#include "../hardware.h"
#include "../conversion.h"

/* The all-pass pole at 32 kHz per Manual value, over 8192 (x 0.45). */
static const int16_t MANUAL_POLES[128] = {
	14842, 14696, 14551, 14407, 14265, 14124, 13985, 13846, 13709, 13573, 13439, 13305, 13173, 13042,
	12912, 12783, 12656, 12529, 12404, 12279, 12156, 11912, 11673, 11438, 11206, 10978, 10754, 10534,
	10317, 10103, 9893, 9686, 9483, 9282, 9084, 8890, 8698, 8509, 8323, 8140, 7959, 7781, 7606, 7433, 7262, 7094,
	6928, 6764, 6603, 6444, 6286, 6131, 5978, 5828, 5679, 5532, 4824, 4159, 3534, 2943, 2386, 1858, 1357, 882, 430,
	0, -410, -802, -1177, -1536, -1880, -2210, -2526, -2831, -3124, -3406, -3678, -3941, -4194, -4439, -4676, -4905,
	-5127, -5342, -5550, -5753, -5949, -6140, -6326, -6506, -6682, -6853, -7020, -7183, -7341, -7496, -7647, -7795,
	-7939, -8080, -8218, -8353, -8486, -8615, -8742, -8866, -8988, -9108, -9225, -9340, -9453, -9564, -9674, -9781,
	-9887, -9990, -10093, -10193, -10292, -10390, -10486, -10581, -10674, -10766, -10857, -10947,
	-10947, -10947
};
/* How far the LFO may raise the pole per Manual value, over 128. */
static const uint8_t MANUAL_SWEEPS[59] = {
	16, 17, 19, 20, 22, 23, 25, 26, 28, 29, 30, 32, 33, 34, 36, 37, 38, 40, 41, 42, 44, 47, 49, 51, 53, 55, 57, 60,
	62, 64, 66, 69, 71, 73, 75, 77, 79, 81, 83, 85, 87, 89, 91, 92, 94, 96, 97, 99, 101, 102, 103, 104, 106, 107,
	108, 110, 118, 123, 127
};

void ss_efx_phaser_init(SS_EFXPhaser *p, double sr) {
	ss_gs_lfo_init(&p->lfo, sr);
	p->scale = SS_GS_HARDWARE_RATE / sr;
	const double delay = fmax(1.0, sr / SS_GS_HARDWARE_RATE);
	p->feedback_delay = (int)floor(delay);
	p->feedback_fraction = delay - p->feedback_delay;
	p->history_length = p->feedback_delay + 1;
	p->history = (double *)calloc(SS_EFX_PHASER_CHANNELS * p->history_length, sizeof(double));
	for(int c = 0; c < SS_EFX_PHASER_CHANNELS; c++) {
		ss_gs_fo_init(&p->dc[c], sr);
		ss_gs_fo_highpass(&p->dc[c], SS_GS_DC_BLOCKER_HZ);
	}
	memset(p->states, 0, sizeof(p->states));
	p->coefficient = 0; p->manual = 0; p->sweep = 0; p->depth = 0; p->resonance = 0;
}
void ss_efx_phaser_free(SS_EFXPhaser *p) { free(p->history); p->history = NULL; }
void ss_efx_phaser_set_manual(SS_EFXPhaser *p, int value) {
	if(value < 0) value = 0;
	if(value > 127) value = 127;
	p->manual = (0.45 * MANUAL_POLES[value]) / 8192.0;
	p->sweep = (0.9 * MANUAL_SWEEPS[value < 58 ? value : 58]) / 128.0;
}
void ss_efx_phaser_set_rate(SS_EFXPhaser *p, double hz) { ss_gs_lfo_set_rate(&p->lfo, hz); }
void ss_efx_phaser_set_depth(SS_EFXPhaser *p, double depth) { p->depth = depth; }
void ss_efx_phaser_set_resonance(SS_EFXPhaser *p, int value) { p->resonance = ss_efx_resonance_gain(value); }
void ss_efx_phaser_step(SS_EFXPhaser *p) {
	const double pole = p->manual + p->sweep * p->depth * fabs(ss_gs_lfo_process(&p->lfo));
	const double t = ((1.0 - pole) / (1.0 + pole)) * p->scale;
	p->coefficient = (t - 1.0) / (t + 1.0);
}
double ss_efx_phaser_process(SS_EFXPhaser *p, int channel, double x) {
	const int h = channel * p->history_length;
	const double newer = p->history[h + p->feedback_delay - 1];
	const double feedback = newer + (p->history[h + p->feedback_delay] - newer) * p->feedback_fraction;
	double y = ss_gs_fo_process(&p->dc[channel], (float)(x + p->resonance * feedback));
	const double a = p->coefficient;
	const int end = (channel + 1) * SS_EFX_PHASER_SECTIONS;
	for(int i = channel * SS_EFX_PHASER_SECTIONS; i < end; i++) {
		const double out = a * y + p->states[i];
		p->states[i] = y - a * out;
		y = out;
	}
	for(int i = h + p->history_length - 1; i > h; i--)
		p->history[i] = p->history[i - 1];
	p->history[h] = y;
	return y;
}
void ss_efx_phaser_clear(SS_EFXPhaser *p) {
	ss_gs_lfo_clear(&p->lfo);
	memset(p->states, 0, sizeof(p->states));
	memset(p->history, 0, (size_t)(SS_EFX_PHASER_CHANNELS * p->history_length) * sizeof(double));
	for(int c = 0; c < SS_EFX_PHASER_CHANNELS; c++) ss_gs_fo_clear(&p->dc[c]);
}
