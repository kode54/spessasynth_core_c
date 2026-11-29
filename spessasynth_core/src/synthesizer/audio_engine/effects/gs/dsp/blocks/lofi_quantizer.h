/*
 * lofi_quantizer.h
 * Lo-Fi 1's quantizer: truncation to 15 or 11 bits, a DC offset and a clamp at
 * full scale, a DC blocker that takes the offset out again, a sample and hold
 * at 16000, 10667 or 8000 Hz and the hardware's two-sample average (a first
 * order low pass at 8 kHz).  Port of upstream
 * effects/gs/implementation/dsp/blocks/lofi_quantizer.ts.
 */
#ifndef SS_GS_BLOCKS_LOFI_QUANTIZER_H
#define SS_GS_BLOCKS_LOFI_QUANTIZER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "delay_line.h"
#include "first_order_filter.h"

/* The newer samples the band-limited read needs around a hold instant, and so
 * the output's latency at rates where the instants fall between samples. */
#define SS_LOFI_LOOKAHEAD 8

typedef struct {
	/* How many host samples late the output is: SS_LOFI_LOOKAHEAD where the
	 * hold instants fall between samples, 0 at 32 kHz and its multiples. */
	int latency;
	SS_GSFirstOrder dcBlocker, smoothing;
	/* One 32 kHz sample in host samples. */
	double step;
	/* The resolution: 2^14 or 2^10 steps, the DC offset and the sign. */
	double steps, offset;
	int sign;
	/* The hold period in host samples, and host samples from the start of
	 * this output sample to the next hold instant. */
	double period, untilHold, held;
	/* Where the hold instants fall between host samples, the hold reads its
	 * value at the exact instant from this line. */
	SS_GSDelay line;
} SS_LoFiQuantizer;

void ss_lofi_quantizer_init(SS_LoFiQuantizer *q, double sample_rate);
void ss_lofi_quantizer_free(SS_LoFiQuantizer *q);
/** The Lo-Fi type (0-8): three resolutions by three hold rates. */
void ss_lofi_quantizer_set_type(SS_LoFiQuantizer *q, int type);
double ss_lofi_quantizer_process(SS_LoFiQuantizer *q, double x);
void ss_lofi_quantizer_clear(SS_LoFiQuantizer *q);

#endif /* SS_GS_BLOCKS_LOFI_QUANTIZER_H */
