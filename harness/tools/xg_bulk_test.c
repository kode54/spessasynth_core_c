/*
 * xg_bulk_test.c
 * XG bulk dump (F0 43 0n 4C) support. Drives the public ss_processor_sysex
 * entry point (F0 already stripped, manufacturer ID first) and checks:
 *   - a part block replays with the same state as the equivalent 1n sequence
 *   - effect blocks sweep in address order (type first, then params)
 *   - a bad checksum drops the whole dump
 *   - GM mode ignores bulk dumps
 *   - drum-part program survives the mode switch (mode-first ordering)
 *   - pan 0 selects random pan
 * Fixtures are the real dumps from examples/AtlantisXG_TheShadows.mid.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if __has_include(<spessasynth_core/spessasynth.h>)
#include <spessasynth_core/spessasynth.h>
#else
#include "spessasynth/spessasynth.h"
#endif

/* The runner snapshot getter is an exported internal symbol; it reads back the
 * clamped effect parameters so bulk and 1n can be compared without depending on
 * the per-type ranges. The array parameter decays to a pointer. */
extern void ss_xg_block_runner_get_snapshot(const struct SS_XGBlockRunner *r,
                                            uint32_t *type, int16_t *params);
#define XG_PARAMS 16

static int failed = 0;
static void check(const char *name, int cond) {
	printf("%s %s\n", cond ? "ok  " : "FAIL", name);
	if(!cond) failed++;
}

/* Build a bulk dump (no F0): 43 00 4C <size:2> <addr:3> <data> <checksum> F7. */
static size_t make_bulk(uint8_t *out, uint8_t ah, uint8_t am, uint8_t al,
                        const uint8_t *data, size_t size) {
	out[0] = 0x43; out[1] = 0x00; out[2] = 0x4c;
	out[3] = (uint8_t)((size >> 7) & 0x7f);
	out[4] = (uint8_t)(size & 0x7f);
	out[5] = ah; out[6] = am; out[7] = al;
	memcpy(out + 8, data, size);
	uint32_t sum = 0;
	for(size_t i = 3; i < 8 + size; i++) sum += out[i];
	out[8 + size] = (uint8_t)((0x80 - (sum & 0x7f)) & 0x7f);
	out[9 + size] = 0xf7;
	return 10 + size;
}

/* Build a 1n parameter change (one value byte). */
static size_t make_param(uint8_t *out, uint8_t a1, uint8_t a2, uint8_t a3, uint8_t v) {
	out[0] = 0x43; out[1] = 0x10; out[2] = 0x4c;
	out[3] = a1; out[4] = a2; out[5] = a3; out[6] = v; out[7] = 0xf7;
	return 8;
}

/* Build a 1n parameter change with two value bytes (effect type / 14-bit). */
static size_t make_param2(uint8_t *out, uint8_t a1, uint8_t a2, uint8_t a3,
                          uint8_t v0, uint8_t v1) {
	out[0] = 0x43; out[1] = 0x10; out[2] = 0x4c;
	out[3] = a1; out[4] = a2; out[5] = a3; out[6] = v0; out[7] = v1; out[8] = 0xf7;
	return 9;
}

static void xg_on(SS_Processor *p) {
	uint8_t m[16];
	size_t n = make_param(m, 0x00, 0x00, 0x7e, 0x00); /* XG reset -> system XG */
	ss_processor_sysex(p, m, n, 0.0);
}

/* Real part-0x0b block (41 bytes) from the trigger file. */
static const uint8_t part0b[41] = {
	0x02,0x00,0x0e,0x62,0x0b,0x01,0x01,0x00,0x4c,0x08,
	0x00,0x78,0x40,0x40,0x40,0x00,0x7f,0x7f,0x00,0x00,
	0x28,0x40,0x40,0x40,0x3e,0x6e,0x0d,0x14,0x40,0x40,
	0x40,0x40,0x0a,0x00,0x00,0x42,0x40,0x40,0x00,0x00,
	0x00
};
/* Real variation effect dump (02 01 40, 33 bytes) and conn dump (02 01 70, 6). */
static const uint8_t vardump[33] = {
	0x07,0x00,0x07,0x36,0x00,0x0e,0x07,0x40,0x00,0x0e,
	0x00,0x09,0x0d,0x24,0x0d,0x74,0x00,0x00,0x00,0x00,
	0x00,0x28,0x46,0x40,0x00,0x00,0x01,0x7f,0x40,0x40,
	0x40,0x40,0x40
};
static const uint8_t conn[6] = { 0x00,0x3c,0x15,0x40,0x2a,0x40 };

static int part_state_equal(const SS_MIDIChannel *x, const SS_MIDIChannel *y) {
	return x->program == y->program &&
	       x->bank_msb == y->bank_msb && x->bank_lsb == y->bank_lsb &&
	       x->midi_params.rx_channel == y->midi_params.rx_channel &&
	       x->midi_params.poly_mode == y->midi_params.poly_mode &&
	       x->midi_params.assign_mode == y->midi_params.assign_mode &&
	       x->midi_params.drum_map == y->midi_params.drum_map &&
	       x->midi_params.key_shift == y->midi_params.key_shift &&
	       x->midi_params.fine_tune == y->midi_params.fine_tune &&
	       x->midi_params.velocity_sense_depth == y->midi_params.velocity_sense_depth &&
	       x->midi_params.velocity_sense_offset == y->midi_params.velocity_sense_offset &&
	       x->midi_params.dry_level == y->midi_params.dry_level &&
	       x->midi_params.random_pan == y->midi_params.random_pan &&
	       x->midi_params.cc1 == y->midi_params.cc1 &&
	       x->midi_params.cc2 == y->midi_params.cc2 &&
	       memcmp(x->midi_controllers, y->midi_controllers, sizeof(x->midi_controllers)) == 0 &&
	       memcmp(x->matrix.depths, y->matrix.depths, sizeof(x->matrix.depths)) == 0;
}

int main(void) {
	uint8_t m[256];
	size_t n;

	/* ── 1. Part block: bulk (a) vs equivalent 1n sequence (b) ───────────── */
	SS_Processor *a = ss_processor_create(44100, NULL);
	SS_Processor *b = ss_processor_create(44100, NULL);
	check("processors created", a && b);
	if(!a || !b) return 1;
	xg_on(a); xg_on(b);

	n = make_bulk(m, 0x08, 0x0b, 0x00, part0b, sizeof(part0b));
	ss_processor_sysex(a, m, n, 0.0);

	/* Mirror ss_xg_part_apply_block: mode, bank, program, then address order
	 * (detune is center = 0 cents, which the 1n path leaves at its default). */
	ss_processor_sysex(b, m, make_param(m, 0x08,0x0b,0x07, part0b[0x07]), 0.0);
	ss_processor_sysex(b, m, make_param(m, 0x08,0x0b,0x01, part0b[0x01]), 0.0);
	ss_processor_sysex(b, m, make_param(m, 0x08,0x0b,0x02, part0b[0x02]), 0.0);
	ss_processor_sysex(b, m, make_param(m, 0x08,0x0b,0x03, part0b[0x03]), 0.0);
	for(int off = 0; off < (int)sizeof(part0b); off++) {
		if(off==0x01||off==0x02||off==0x03||off==0x07||off==0x09||off==0x0a) continue;
		ss_processor_sysex(b, m, make_param(m, 0x08,0x0b,(uint8_t)off, part0b[off]), 0.0);
	}

	SS_MIDIChannel *ca = a->midi_channels[0x0b];
	SS_MIDIChannel *cb = b->midi_channels[0x0b];
	check("part program 98", ca->program == 98);
	check("part bank 0:14", ca->bank_msb == 0 && ca->bank_lsb == 14);
	check("part rx channel 11", ca->midi_params.rx_channel == 11);
	check("part poly mode", ca->midi_params.poly_mode == true);
	check("part assign mode 1", ca->midi_params.assign_mode == 1);
	check("part melodic (drum_map 0)", ca->midi_params.drum_map == 0);
	check("part key shift +12", ca->midi_params.key_shift == 12.0);
	check("part detune center (0 cents)", ca->midi_params.fine_tune == 0.0);
	check("part velocity depth/offset 64",
	      ca->midi_params.velocity_sense_depth == 64 && ca->midi_params.velocity_sense_offset == 64);
	check("part dry level 127", ca->midi_params.dry_level == 127);
	check("part pan 64 (not random)", ca->midi_params.random_pan == false &&
	      (ca->midi_controllers[SS_MIDCON_PAN] >> 7) == 64);
	check("part volume 120", (ca->midi_controllers[SS_MIDCON_MAIN_VOLUME] >> 7) == 120);
	check("part variation send 40", (ca->midi_controllers[SS_MIDCON_VARIATION_DEPTH] >> 7) == 40);
	check("part reverb/chorus send 0",
	      (ca->midi_controllers[SS_MIDCON_REVERB_DEPTH] >> 7) == 0 &&
	      (ca->midi_controllers[SS_MIDCON_CHORUS_DEPTH] >> 7) == 0);
	check("part cutoff 62", (ca->midi_controllers[SS_MIDCON_BRIGHTNESS] >> 7) == 62);
	check("part resonance 110", (ca->midi_controllers[SS_MIDCON_FILTER_RESONANCE] >> 7) == 110);
	check("part attack 13 / decay 20",
	      (ca->midi_controllers[SS_MIDCON_ATTACK_TIME] >> 7) == 13 &&
	      (ca->midi_controllers[SS_MIDCON_DECAY_TIME] >> 7) == 20);
	check("part MW->pitch matrix cell 64", ca->matrix.depths[SS_MTX_SRC_MOD_WHEEL * 11 + SS_MTX_DST_PITCH] == 64);
	check("part bulk == 1n equivalence", part_state_equal(ca, cb));

	/* ── 2. Effect bulk: variation type + mixing fields, params vs 1n ────── */
	SS_Processor *ea = ss_processor_create(44100, NULL);
	SS_Processor *eb = ss_processor_create(44100, NULL);
	xg_on(ea); xg_on(eb);
	n = make_bulk(m, 0x02, 0x01, 0x40, vardump, sizeof(vardump));
	ss_processor_sysex(ea, m, n, 0.0);
	n = make_bulk(m, 0x02, 0x01, 0x70, conn, sizeof(conn));
	ss_processor_sysex(ea, m, n, 0.0);

	/* Equivalent 1n sequence on eb. */
	ss_processor_sysex(eb, m, make_param2(m, 0x02,0x01,0x40, vardump[0], vardump[1]), 0.0);
	for(int k = 0; k < 10; k++)
		ss_processor_sysex(eb, m, make_param2(m, 0x02,0x01,(uint8_t)(0x42+2*k),
		                                      vardump[2+2*k], vardump[3+2*k]), 0.0);
	ss_processor_sysex(eb, m, make_param(m, 0x02,0x01,0x56, vardump[22]), 0.0);
	ss_processor_sysex(eb, m, make_param(m, 0x02,0x01,0x57, vardump[23]), 0.0);
	ss_processor_sysex(eb, m, make_param(m, 0x02,0x01,0x58, vardump[24]), 0.0);
	ss_processor_sysex(eb, m, make_param(m, 0x02,0x01,0x59, vardump[25]), 0.0);
	ss_processor_sysex(eb, m, make_param(m, 0x02,0x01,0x5a, vardump[26]), 0.0);
	ss_processor_sysex(eb, m, make_param(m, 0x02,0x01,0x5b, vardump[27]), 0.0);
	for(int k = 0; k < 6; k++)
		ss_processor_sysex(eb, m, make_param(m, 0x02,0x01,(uint8_t)(0x70+k), conn[k]), 0.0);

	check("variation type 0x0700", ss_xg_block_get_type(ea->xg_variation) == 0x0700);
	check("variation return 0x46", ea->xg_variation->return_level == 0x46);
	check("variation pan 0x40", ea->xg_variation->pan == 0x40);
	check("variation sends 0", ea->xg_variation->send_to_reverb == 0 &&
	      ea->xg_variation->send_to_chorus == 0);
	check("variation connection system", ea->xg_variation_insertion == false &&
	      ea->xg_variation->insertion == false);
	check("variation part 127", ea->xg_variation->part_number == 127);
	{
		uint32_t ta = 0, tb = 0;
		int16_t pa[XG_PARAMS], pb[XG_PARAMS];
		ss_xg_block_runner_get_snapshot(ea->xg_variation->runner, &ta, pa);
		ss_xg_block_runner_get_snapshot(eb->xg_variation->runner, &tb, pb);
		check("variation params bulk == 1n (incl conn 10-15)",
		      ta == tb && memcmp(pa, pb, sizeof(pa)) == 0);
	}

	/* ── 3. Bad checksum drops the whole dump ──────────────────────────── */
	SS_Processor *c = ss_processor_create(44100, NULL);
	xg_on(c);
	n = make_bulk(m, 0x08, 0x0b, 0x00, part0b, sizeof(part0b));
	m[8 + 0x03] ^= 0x01; /* corrupt the program byte, leave checksum stale */
	ss_processor_sysex(c, m, n, 0.0);
	check("bad checksum: program not applied", c->midi_channels[0x0b]->program == 0);
	check("bad checksum: bank not applied", c->midi_channels[0x0b]->bank_lsb == 0);

	/* ── 4. GM mode ignores bulk dumps ─────────────────────────────────── */
	SS_Processor *g = ss_processor_create(44100, NULL);
	g->midi_params.system = SS_SYSTEM_GM;
	n = make_bulk(m, 0x08, 0x0b, 0x00, part0b, sizeof(part0b));
	ss_processor_sysex(g, m, n, 0.0);
	check("GM gate: bulk ignored", g->midi_channels[0x0b]->program == 0);

	/* ── 5. Drum part: program survives the mode switch (mode-first) ───── */
	SS_Processor *d = ss_processor_create(44100, NULL);
	xg_on(d);
	uint8_t drumpart[41];
	memcpy(drumpart, part0b, sizeof(drumpart));
	drumpart[0x07] = 0x01; /* part mode = drum */
	drumpart[0x01] = 0x7f; /* bank MSB 127 (XG drum) */
	drumpart[0x02] = 0x00;
	drumpart[0x03] = 0x62; /* program 98 */
	n = make_bulk(m, 0x08, 0x0b, 0x00, drumpart, sizeof(drumpart));
	ss_processor_sysex(d, m, n, 0.0);
	check("drum part mode 1", d->midi_channels[0x0b]->midi_params.drum_map == 1);
	check("drum part program 98 survives", d->midi_channels[0x0b]->program == 98);

	/* ── 6. Pan 0 selects random pan ───────────────────────────────────── */
	SS_Processor *r = ss_processor_create(44100, NULL);
	xg_on(r);
	uint8_t randpart[41];
	memcpy(randpart, part0b, sizeof(randpart));
	randpart[0x0e] = 0x00; /* pan 0 -> random */
	n = make_bulk(m, 0x08, 0x0b, 0x00, randpart, sizeof(randpart));
	ss_processor_sysex(r, m, n, 0.0);
	check("pan 0 -> random pan", r->midi_channels[0x0b]->midi_params.random_pan == true);

	/* ── 7. Extended part block (08 pp 30): supported subset applied, no corruption ──
	 * Real XG files dump a 63-byte extended block after the standard one. Its
	 * 0x4d-0x68 region (pressure/CC1/CC2 matrix, AC1/AC2, portamento) is applied
	 * at absolute addresses; rx/mode/program/volume (below 0x30) stay untouched. */
	SS_Processor *e = ss_processor_create(44100, NULL);
	xg_on(e);
	n = make_bulk(m, 0x08, 0x0b, 0x00, part0b, sizeof(part0b));
	ss_processor_sysex(e, m, n, 0.0);
	uint8_t ext[63];
	memset(ext, 0x01, sizeof(ext));
	n = make_bulk(m, 0x08, 0x0b, 0x30, ext, sizeof(ext));
	ss_processor_sysex(e, m, n, 0.0);
	SS_MIDIChannel *ce = e->midi_channels[0x0b];
	check("extended: program stays 98", ce->program == 98);
	check("extended: rx stays 11", ce->midi_params.rx_channel == 11);
	check("extended: stays melodic", ce->midi_params.drum_map == 0);
	check("extended: volume stays 120",
	      (ce->midi_controllers[SS_MIDCON_MAIN_VOLUME] >> 7) == 120);
	check("extended: AC1/AC2 applied", ce->midi_params.cc1 == 1 && ce->midi_params.cc2 == 1);
	check("extended: channel-pressure matrix applied",
	      ce->matrix.depths[SS_MTX_SRC_CHANNEL_PRESSURE * SS_MATRIX_DEST_COUNT + SS_MTX_DST_CUTOFF] == 1);
	check("extended: portamento switch applied",
	      (ce->midi_controllers[SS_MIDCON_PORTAMENTO_ON_OFF] >> 7) == 127);

	ss_processor_free(a); ss_processor_free(b);
	ss_processor_free(ea); ss_processor_free(eb);
	ss_processor_free(c); ss_processor_free(g);
	ss_processor_free(d); ss_processor_free(r);
	ss_processor_free(e);

	printf("\n%s\n", failed ? "FAILED" : "all checks passed");
	return failed ? 1 : 0;
}