/*
 * lofi_quantizer.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/lofi_quantizer.ts.
 */
#define _USE_MATH_DEFINES
#include <math.h>
#include <string.h>

#include "lofi_quantizer.h"
#include "../hardware.h"

/* Lo-Fi 1's types (0-8) as three resolutions by three hold rates. */
/* 15 bits with the sign, a tiny DC offset, the wet inverted. */
#define Q_RES_STEPS_15 16384.0
#define Q_RES_OFFSET_15 0.0009765625 /* 2 ** -10 */
/* 11 bits, a small offset, inverted. */
#define Q_RES_STEPS_11 1024.0
#define Q_RES_OFFSET_11 0.015625 /* 2 ** -6 */
/* 11 bits, a quarter of full scale as offset (the positive peaks clip at
 * 0.75), not inverted. */
#define Q_RES_OFFSET_11P 0.25

static const double Q_STEPS[3] = { Q_RES_STEPS_15, Q_RES_STEPS_11, Q_RES_STEPS_11 };
static const double Q_OFFSETS[3] = { Q_RES_OFFSET_15, Q_RES_OFFSET_11, Q_RES_OFFSET_11P };
static const int Q_SIGNS[3] = { -1, -1, 1 };
/* The hold periods in 32 kHz samples: 16000, 10667 and 8000 Hz. */
static const double Q_PERIODS[3] = { 2, 3, 4 };

void ss_lofi_quantizer_init(SS_LoFiQuantizer *q, double sample_rate) {
	q->step = sample_rate / SS_GS_HARDWARE_RATE;
	/* At 32 kHz and its multiples the instants are whole samples. */
	q->latency = q->step == floor(q->step) ? 0 : SS_LOFI_LOOKAHEAD;
	ss_gs_delay_init(&q->line, SS_LOFI_LOOKAHEAD + 2);
	ss_gs_fo_init(&q->dcBlocker, sample_rate);
	ss_gs_fo_highpass(&q->dcBlocker, SS_GS_DC_BLOCKER_HZ);
	ss_gs_fo_init(&q->smoothing, sample_rate);
	ss_gs_fo_lowpass(&q->smoothing, 8000, 127.0 / 128.0);
	q->steps = Q_STEPS[0];
	q->offset = Q_OFFSETS[0];
	q->sign = Q_SIGNS[0];
	q->period = Q_PERIODS[0] * q->step;
}

void ss_lofi_quantizer_free(SS_LoFiQuantizer *q) {
	ss_gs_delay_free(&q->line);
}

void ss_lofi_quantizer_set_type(SS_LoFiQuantizer *q, int type) {
	const int res = type / 3;
	q->steps = Q_STEPS[res];
	q->offset = Q_OFFSETS[res];
	q->sign = Q_SIGNS[res];
	q->period = Q_PERIODS[type % 3] * q->step;
}

double ss_lofi_quantizer_process(SS_LoFiQuantizer *q, double x) {
	const double quantized = ((double)q->sign * trunc(x * q->steps)) / q->steps;
	double clamped = quantized + q->offset;
	if(clamped > 1) clamped = 1;
	else if(clamped < -1) clamped = -1;
	const double d = ss_gs_fo_process(&q->dcBlocker, clamped);
	/* At 32 kHz the instants are whole samples; elsewhere the value is read at
	 * the exact instant, latency samples back, and steps on the next sample. */
	ss_gs_delay_write(&q->line, (float)d);
	if(q->untilHold < 1 - 1e-9) {
		q->held = q->latency
			? ss_gs_delay_read_sinc(&q->line,
				(double)q->latency - fmax(0.0, q->untilHold))
			: d;
		q->untilHold += q->period;
	}
	q->untilHold -= 1;
	return ss_gs_fo_process(&q->smoothing, q->held);
}

void ss_lofi_quantizer_clear(SS_LoFiQuantizer *q) {
	ss_gs_fo_clear(&q->dcBlocker);
	ss_gs_fo_clear(&q->smoothing);
	/* The first hold is one 32 kHz sample in, like the hardware's counter. */
	q->untilHold = q->step;
	q->held = 0;
	ss_gs_delay_clear(&q->line);
}
