/*
 * send_input.h
 * The system effects' input: a DC blocker then the PRE-LPF. Port of upstream
 * effects/gs/implementation/dsp/blocks/send_input.ts.
 */
#ifndef SS_GS_BLOCKS_SEND_INPUT_H
#define SS_GS_BLOCKS_SEND_INPUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "first_order_filter.h"

typedef struct { SS_GSFirstOrder dc, lp; } SS_GSSend;

void ss_gs_send_init(SS_GSSend *s, double sr);
void ss_gs_send_pre_lp(SS_GSSend *s, int value);
float ss_gs_send_process(SS_GSSend *s, float x);
void ss_gs_send_clear(SS_GSSend *s);

#endif /* SS_GS_BLOCKS_SEND_INPUT_H */
