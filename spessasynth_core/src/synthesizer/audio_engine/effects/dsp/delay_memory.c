/*
 * delay_memory.c
 * Port of upstream effects/dsp/delay_memory.ts.
 */
#include <stdlib.h>
#include <string.h>

#include "delay_memory.h"

void ss_dsp_delay_memory_init(SS_DSPDelayMemory *m) {
	m->buffer = NULL; m->length = 0; m->cursor = 0;
	m->lines = NULL; m->offsets = NULL; m->line_count = 0; m->line_cap = 0;
}
void ss_dsp_delay_memory_free(SS_DSPDelayMemory *m) {
	for(size_t i = 0; i < m->line_count; i++) {
		ss_dsp_delay_free(m->lines[i]); /* view: frees only the struct */
		free(m->lines[i]);
	}
	free(m->lines);
	free(m->offsets);
	free(m->buffer);
	m->buffer = NULL; m->lines = NULL; m->offsets = NULL;
	m->length = 0; m->cursor = 0; m->line_count = 0; m->line_cap = 0;
}
void ss_dsp_delay_memory_rewind(SS_DSPDelayMemory *m) { m->cursor = 0; }

SS_DSPDelay *ss_dsp_delay_memory_line(SS_DSPDelayMemory *m, unsigned maxDelay) {
	const unsigned size = ss_dsp_delay_size_for(maxDelay);
	const unsigned offset = (unsigned)m->cursor;
	m->cursor += size;
	if(m->cursor > m->length) {
		/* Move the lines made so far to the larger buffer. */
		float *grown = (float *)realloc(m->buffer, m->cursor * sizeof(float));
		if(!grown) return NULL;
		m->buffer = grown;
		m->length = m->cursor;
		for(size_t i = 0; i < m->line_count; i++)
			m->lines[i]->buf = m->buffer + m->offsets[i];
	}
	if(m->line_count == m->line_cap) {
		const size_t nc = m->line_cap ? m->line_cap * 2 : 8;
		SS_DSPDelay **nl = (SS_DSPDelay **)realloc(m->lines, nc * sizeof(*nl));
		if(!nl) return NULL;
		m->lines = nl;
		unsigned *no = (unsigned *)realloc(m->offsets, nc * sizeof(*no));
		if(!no) return NULL;
		m->offsets = no;
		m->line_cap = nc;
	}
	SS_DSPDelay *line = (SS_DSPDelay *)calloc(1, sizeof(*line));
	if(!line) return NULL;
	ss_dsp_delay_init_view(line, m->buffer + offset, size);
	m->lines[m->line_count] = line;
	m->offsets[m->line_count] = offset;
	m->line_count++;
	return line;
}
