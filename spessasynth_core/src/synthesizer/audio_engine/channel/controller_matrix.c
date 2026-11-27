/*
 * controller_matrix.c
 * Port of upstream controller_matrix.ts (SFe 4.0 overhaul).
 */
#include <string.h>

#include "controller_matrix.h"

#define D SS_MATRIX_DEST_COUNT
#define S SS_MATRIX_SOURCE_COUNT

/* Centered destinations rest at 64, the LFO depths at 0. */
static const uint8_t NEUTRAL[SS_MATRIX_DEST_COUNT] = {
	64, /* pitch */
	64, /* cutoff */
	64, /* amplitude */
	64, /* lfo1Rate */
	0, 0, 0, /* lfo1 depths */
	64, /* lfo2Rate */
	0, 0, 0 /* lfo2 depths */
};

/* Full range of each destination (SC-88Pro / XG manuals). Pitch is in
 * semitone steps instead; rates Hz, amplitude and LFO amplitude fractions. */
static const double RANGE[SS_MATRIX_DEST_COUNT] = {
	0,    /* pitch: semitone steps */
	9600, /* cutoff */
	1,    /* amplitude */
	10,   /* lfo1Rate */
	600,  /* lfo1Pitch */
	2400, /* lfo1Filter */
	1,    /* lfo1Amplitude */
	10,   /* lfo2Rate */
	600,  /* lfo2Pitch */
	2400, /* lfo2Filter */
	1     /* lfo2Amplitude */
};

uint16_t ss_source_value_14bit(int w) {
	if(w < 0) w = 0;
	if(w > 16383) w = 16383;
	if(w <= 8192) return (uint16_t)w;
	return (uint16_t)(8192 + (int)((8192.0 * (w - 8192)) / 8191.0 + 0.5));
}

static void update_flags(SS_ControllerMatrix *m) {
	const uint8_t *d = m->depths;
	bool active = false, paf = false, pitch_wheel = false, lfo1 = false, lfo2 = false;
	for(int s = 0; s < S; s++) {
		const int row = s * D;
		for(int dest = 0; dest < D; dest++) {
			if(d[row + dest] == NEUTRAL[dest]) continue;
			active = true;
			if(s == SS_MTX_SRC_POLY_PRESSURE) paf = true;
			if(s == SS_MTX_SRC_PITCH_WHEEL) pitch_wheel = true;
			if(dest >= SS_MTX_DST_LFO1_PITCH && dest <= SS_MTX_DST_LFO1_AMPLITUDE)
				lfo1 = true;
			else if(dest >= SS_MTX_DST_LFO2_PITCH)
				lfo2 = true;
		}
	}
	m->active = active;
	m->poly_pressure_active = paf;
	m->pitch_wheel_active = pitch_wheel;
	m->lfo1_active = lfo1;
	m->lfo2_active = lfo2;
	if(!active) memset(m->outputs, 0, sizeof(m->outputs));
}

void ss_controller_matrix_reset(SS_ControllerMatrix *m) {
	for(int s = 0; s < S; s++)
		memcpy(m->depths + s * D, NEUTRAL, D);
	memset(m->outputs, 0, sizeof(m->outputs));
	m->is_xg = false;
	m->active = false;
	m->poly_pressure_active = false;
	m->pitch_wheel_active = false;
	m->per_note_rows = false;
	m->lfo1_active = false;
	m->lfo2_active = false;
	m->vibrato_rate = 0;
}

void ss_controller_matrix_init(SS_ControllerMatrix *m) {
	ss_controller_matrix_reset(m);
}

void ss_controller_matrix_set_cell(SS_ControllerMatrix *m, bool is_xg,
                                   SS_MatrixSource source,
                                   SS_MatrixDestination dest, uint8_t value) {
	if(is_xg != m->is_xg) {
		ss_controller_matrix_reset(m);
		m->is_xg = is_xg;
	}
	/* Pitch control goes from -24 to +24 semitones on both systems. */
	if(dest == SS_MTX_DST_PITCH) {
		if(value < 0x28) value = 0x28;
		if(value > 0x58) value = 0x58;
	}
	m->depths[source * D + dest] = value;
	update_flags(m);
}

void ss_controller_matrix_load(SS_ControllerMatrix *m, bool is_xg,
                               const uint8_t *depths, size_t count) {
	ss_controller_matrix_reset(m);
	m->is_xg = is_xg;
	if(count > sizeof(m->depths)) count = sizeof(m->depths);
	memcpy(m->depths, depths, count);
	update_flags(m);
}

static void compute_row(SS_ControllerMatrix *m, int offset) {
	const uint8_t *depths = m->depths;
	const double *values = m->values;
	double *out = m->outputs;
	for(int dest = 0; dest < D; dest++) {
		const uint8_t neutral = NEUTRAL[dest];
		double sum = 0;
		for(int s = 0; s < S; s++) {
			const uint8_t d = depths[s * D + dest];
			if(d == neutral) continue;
			double scale;
			if(dest == SS_MTX_DST_PITCH)
				scale = (double)((int)d - 64) * 100.0;
			else if(neutral == 64)
				scale = ((double)((int)d - 64) / 64.0) * RANGE[dest];
			else
				scale = ((double)d / 127.0) * RANGE[dest];
			sum += scale * values[s];
		}
		out[offset + dest] = sum;
	}
	out[offset + SS_MTX_DST_LFO1_RATE] += m->vibrato_rate;
}

void ss_controller_matrix_recompute(SS_ControllerMatrix *m,
                                    const int16_t *controllers,
                                    int pitch_wheel, int pressure,
                                    int cc1, int cc2,
                                    const uint8_t *poly_pressures,
                                    const int16_t *pitch_wheels) {
	if(!m->active) return;
	double *v = m->values;
	v[SS_MTX_SRC_MOD_WHEEL] = (double)(controllers[1] >> 7) / 127.0;
	v[SS_MTX_SRC_PITCH_WHEEL] = ((double)ss_source_value_14bit(pitch_wheel) - 8192.0) / 8192.0;
	v[SS_MTX_SRC_CHANNEL_PRESSURE] = (double)pressure / 127.0;
	v[SS_MTX_SRC_POLY_PRESSURE] = 0;
	v[SS_MTX_SRC_CC1] = (double)(controllers[cc1] >> 7) / 127.0;
	v[SS_MTX_SRC_CC2] = (double)(controllers[cc2] >> 7) / 127.0;
	/* Up to 10 Hz either way, for special cases such as J-Cycle.mid */
	m->vibrato_rate = ((double)(controllers[76] - 8192) / 8192.0) * RANGE[SS_MTX_DST_LFO1_RATE];
	compute_row(m, SS_MATRIX_CHANNEL_ROW);

	const bool per_note = pitch_wheels != NULL && m->pitch_wheel_active;
	m->per_note_rows = per_note;
	if(!per_note && !m->poly_pressure_active) return;
	for(int key = 0; key < 128; key++) {
		const uint8_t p = poly_pressures[key];
		if(per_note)
			v[SS_MTX_SRC_PITCH_WHEEL] =
				((double)ss_source_value_14bit(pitch_wheels[key]) - 8192.0) / 8192.0;
		else if(p == 0)
			continue;
		v[SS_MTX_SRC_POLY_PRESSURE] = (double)p / 127.0;
		compute_row(m, key * D);
	}
}