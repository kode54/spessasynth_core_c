/*
 * controller_matrix.h
 * The GS and XG controller matrix of one channel. Port of upstream
 * controller_matrix.ts (SFe 4.0 overhaul): sources drive pitch, cutoff,
 * amplitude and the LFOs through a depth table set by System Exclusive,
 * producing precomputed outputs that render_voice adds directly. Replaces
 * the old dynamic-modulator implementation.
 */
#ifndef SS_CONTROLLER_MATRIX_H
#define SS_CONTROLLER_MATRIX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(_MSC_VER) && __has_include("spessasynth_exports.h")
#include "spessasynth_exports.h"
#elif !defined(SPESSASYNTH_EXPORTS)
#define SPESSASYNTH_EXPORTS
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define SS_MATRIX_SOURCE_COUNT 6
#define SS_MATRIX_DEST_COUNT 11
/* Per-key rows 0..127, then the whole-channel row. */
#define SS_MATRIX_CHANNEL_ROW (128 * SS_MATRIX_DEST_COUNT)

typedef enum {
	SS_MTX_SRC_MOD_WHEEL = 0,
	SS_MTX_SRC_PITCH_WHEEL = 1,
	SS_MTX_SRC_CHANNEL_PRESSURE = 2,
	SS_MTX_SRC_POLY_PRESSURE = 3,
	SS_MTX_SRC_CC1 = 4,
	SS_MTX_SRC_CC2 = 5
} SS_MatrixSource;

typedef enum {
	SS_MTX_DST_PITCH = 0,
	SS_MTX_DST_CUTOFF = 1,
	SS_MTX_DST_AMPLITUDE = 2,
	SS_MTX_DST_LFO1_RATE = 3,
	SS_MTX_DST_LFO1_PITCH = 4,
	SS_MTX_DST_LFO1_FILTER = 5,
	SS_MTX_DST_LFO1_AMPLITUDE = 6,
	SS_MTX_DST_LFO2_RATE = 7,
	SS_MTX_DST_LFO2_PITCH = 8,
	SS_MTX_DST_LFO2_FILTER = 9,
	SS_MTX_DST_LFO2_AMPLITUDE = 10
} SS_MatrixDestination;

typedef struct {
	bool is_xg; /* rules of the last written cell: GS linear amplitude, XG dB */
	bool active;
	bool poly_pressure_active;
	bool per_note_rows;
	bool lfo1_active;
	bool lfo2_active;
	uint8_t depths[SS_MATRIX_SOURCE_COUNT * SS_MATRIX_DEST_COUNT];
	double outputs[SS_MATRIX_CHANNEL_ROW + SS_MATRIX_DEST_COUNT];
	/* private state */
	double values[SS_MATRIX_SOURCE_COUNT];
	bool pitch_wheel_active;
	double vibrato_rate;
} SS_ControllerMatrix;

void SPESSASYNTH_EXPORTS ss_controller_matrix_init(SS_ControllerMatrix *m);
void SPESSASYNTH_EXPORTS ss_controller_matrix_reset(SS_ControllerMatrix *m);
void SPESSASYNTH_EXPORTS ss_controller_matrix_set_cell(SS_ControllerMatrix *m,
                                                       bool is_xg,
                                                       SS_MatrixSource source,
                                                       SS_MatrixDestination dest,
                                                       uint8_t value);
void SPESSASYNTH_EXPORTS ss_controller_matrix_load(SS_ControllerMatrix *m,
                                                   bool is_xg,
                                                   const uint8_t *depths,
                                                   size_t count);
/* Recompute outputs from current controller state.
 * controllers: 14-bit CC table (index 1 = mod wheel, 76 = vibrato rate).
 * pitch_wheel: global 14-bit pitch wheel; pressure: channel pressure 0..127.
 * cc1/cc2: the assignable controller numbers. poly_pressures: per-key 0..127.
 * pitch_wheels: per-note 14-bit wheels, or NULL when not in per-note mode. */
void SPESSASYNTH_EXPORTS ss_controller_matrix_recompute(SS_ControllerMatrix *m,
                                                        const int16_t *controllers,
                                                        int pitch_wheel, int pressure,
                                                        int cc1, int cc2,
                                                        const uint8_t *poly_pressures,
                                                        const int16_t *pitch_wheels);

#ifdef __cplusplus
}
#endif

#endif /* SS_CONTROLLER_MATRIX_H */