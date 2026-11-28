/*
 * shelf_eq.h
 * The "EQ" box of the manuals: a first order low shelf into a first order
 * high shelf, each -12 to +12 dB, unity at 0 dB.  Port of upstream
 * effects/gs/implementation/dsp/blocks/shelf_eq.ts.
 */
#ifndef SS_GS_BLOCKS_SHELF_EQ_H
#define SS_GS_BLOCKS_SHELF_EQ_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "first_order_filter.h"

/* The corners the labels print vs where the hardware's corners really are
 * (the low shelves sit above their labels). */
#define SS_EFX_SHELF_LOW_200 224.5
#define SS_EFX_SHELF_LOW_400 425.0
#define SS_EFX_SHELF_HIGH_4K 3969.0
#define SS_EFX_SHELF_HIGH_8K 8012.0

typedef struct { SS_GSFirstOrder low, high; } SS_EFXShelfEQ;

void ss_efx_shelf_eq_init(SS_EFXShelfEQ *s, double sr);
void ss_efx_shelf_eq_set_low(SS_EFXShelfEQ *s, double freq, double gain_db);
void ss_efx_shelf_eq_set_high(SS_EFXShelfEQ *s, double freq, double gain_db);
double ss_efx_shelf_eq_process(SS_EFXShelfEQ *s, double x);
void ss_efx_shelf_eq_clear(SS_EFXShelfEQ *s);

#endif /* SS_GS_BLOCKS_SHELF_EQ_H */
