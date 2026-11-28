/**
 * auto_pan.c
 * Auto Pan (0x0126) — the Sound Canvas VA tremolo body with the LFO running
 * against the two channels (a linear crossfade). Port of upstream
 * effects/gs/implementation/dsp/effects/auto_pan.ts; the shared body lives in
 * tremolo_effect.c.
 */

#include "../insertion_internal.h"

SS_InsertionProcessor *ss_insertion_auto_pan_create(uint32_t type, uint32_t sample_rate,
                                                    uint32_t max_buf_size) {
	return ss_insertion_tremolo_pan_create(type, sample_rate, max_buf_size, true);
}