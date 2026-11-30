/**
 * soundfont_reader.c
 * Parses SoundFont2 (SF2), SF3 (Ogg Vorbis compressed), and SF2Pack
 * files into SS_SoundBank.
 *
 * SF2 spec: https://freepats.zenvoid.org/sf2/sfspec24.pdf
 * SF3 format: https://github.com/FluidSynth/fluidsynth/wiki/SoundFont3Format
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define strncasecmp _strnicmp
#endif

#if __has_include(<spessasynth_core/spessasynth.h>)
#include <spessasynth_core/file.h>
#include <spessasynth_core/midi_enums.h>
#include <spessasynth_core/riff_chunk.h>
#include <spessasynth_core/soundbank.h>
#else
#include "spessasynth/midi/midi_enums.h"
#include "spessasynth/soundbank/soundbank.h"
#include "spessasynth/utils/file.h"
#include "spessasynth/utils/riff_chunk.h"
#endif

#include "modulator_curve.h"

/* ── Internal helpers ───────────────────────────────────────────────────── */

static int16_t read_s16le(SS_File *file, size_t pos) {
	uint16_t u = (uint16_t)ss_file_read_le16(file, pos);
	return (int16_t)u;
}

static int8_t read_s8(SS_File *file, size_t pos) {
	uint8_t b = ss_file_read_u8(file, pos);
	return (int8_t)b;
}

/* ── Modulator reader ────────────────────────────────────────────────────── */

/* SF2 2.04 §8.2 / SFe 4.0 §7.2: a modulator with an illegal source is
 * ignored. CC sources 0/6/32/38/98-101/120+ are illegal; non-CC sources must
 * be general ones -- modulationDepthRange (17) is an SFe-only source -- and
 * curve bits above custom (4) are unknown. */
static bool illegal_mod_source(uint16_t se, bool is_sfe) {
	const uint8_t bits = (se >> 10) & 0x3F;
	if(bits > 4) return true;
	const bool is_cc = (se & 0x80) != 0;
	const uint8_t idx = se & 0x7F;
	if(is_cc)
		return idx == 0 || idx == 6 || idx == 32 || idx == 38 ||
		       (idx >= 98 && idx <= 101) || idx >= 120;
	switch(idx) {
		case SS_MODSRC_NO_CONTROLLER:
		case SS_MODSRC_NOTE_ON_VELOCITY:
		case SS_MODSRC_NOTE_ON_KEYNUM:
		case SS_MODSRC_POLY_PRESSURE:
		case SS_MODSRC_CHANNEL_PRESSURE:
		case SS_MODSRC_PITCH_WHEEL:
		case SS_MODSRC_PITCH_WHEEL_RANGE:
			return false;
		case SS_MODSRC_MODULATION_DEPTH_RANGE:
			return !is_sfe;
		default:
			return true;
	}
}

/* The destinations a modulator may have: every generator the bank model
 * knows. A reserved gap number is unknown, and so is endOper, which only ends
 * a generator list. Pre-SFe files only know generators up to endOper. */
static bool unknown_mod_dest(uint16_t dest, bool is_sfe) {
	if(!is_sfe && dest > (uint16_t)SS_GEN_END_OPER) return true;
	if(dest >= (uint16_t)SS_GEN_COUNT) return true;
	switch(dest) {
		case SS_GEN_UNUSED1:
		case SS_GEN_UNUSED2:
		case SS_GEN_UNUSED3:
		case SS_GEN_UNUSED4:
		case SS_GEN_RESERVED1:
		case SS_GEN_RESERVED2:
		case SS_GEN_RESERVED3:
		case SS_GEN_UNUSED5:
		case SS_GEN_END_OPER:
			return true;
		default:
			return false;
	}
}

/* SFe custom curves (CURV chunk, spec 5.4): a DWORD count, then per curve a
 * 40-byte name, a WORD point count and that many (x:WORD, y:WORD) points.
 * Modulators index this raw list; an invalid curve is left empty (count 0),
 * but its full record is consumed so the numbering of the others holds.
 * A chunk whose sizes do not add up (truncated, trailing bytes, short header)
 * makes the whole SFe bank invalid. */
static SS_CustomCurve *read_curves(SS_File *file, size_t *out_count, bool *out_ok) {
	*out_count = 0;
	*out_ok = false;
	if(!file) return NULL;
	const size_t size = ss_file_size(file);
	if(size < 4) return NULL; /* too short even for the count */
	const size_t count = ss_file_read_le(file, 0, 4);
	if(count > size) return NULL; /* every record takes more bytes than its index */
	SS_CustomCurve *curves = (SS_CustomCurve *)calloc(count ? count : 1, sizeof(SS_CustomCurve));
	if(!curves) return NULL;
	size_t pos = 4;
	bool ok = true;
	for(size_t c = 0; c < count && ok; c++) {
		if(pos + 42 > size) { ok = false; break; } /* truncated name + point count */
		pos += 40; /* name */
		const size_t point_count = ss_file_read_le(file, pos, 2);
		pos += 2;
		if(pos + point_count * 4 > size) { ok = false; break; } /* truncated points */
		const size_t record_end = pos + point_count * 4;
		/* The points read unsigned; the curve validates them: at least two,
		 * 0..16384 each, and x never goes back. */
		bool valid = point_count >= 2;
		SS_CurvePoint *points = NULL;
		if(valid) {
			points = (SS_CurvePoint *)malloc(point_count * sizeof(SS_CurvePoint));
			if(!points) { ok = false; break; }
			int prev_x = -1;
			for(size_t i = 0; i < point_count; i++) {
				const int x = (int)ss_file_read_le(file, pos, 2);
				const int y = (int)ss_file_read_le(file, pos + 2, 2);
				pos += 4;
				if(x > 16384 || y > 16384 || x < prev_x) valid = false;
				prev_x = x;
				points[i].x = x;
				points[i].y = y;
			}
		}
		if(valid) {
			curves[c].points = points;
			curves[c].count = point_count;
		} else {
			free(points);
		}
		pos = record_end; /* an invalid curve still consumes its record */
	}
	if(ok && pos != size) ok = false; /* trailing bytes after the last curve */
	if(!ok) {
		for(size_t c = 0; c < count; c++) free((void *)curves[c].points);
		free(curves);
		return NULL;
	}
	*out_ok = true;
	*out_count = count;
	return curves;
}

#define SS_MOD_EXTENDED_FLAG 0x8000
#define SS_XMOD_BYTE_SIZE 16
/* read_mod_chunk sets *out_count to this on allocation failure. */
#define SS_MOD_CHUNK_OOM ((size_t)-1)

/* The curve a source resolves to: a built-in curve (curve bits 0-3) always
 * resolves (the synth derives it from the source enum), while a custom curve
 * (bits 4, SFe only) needs a valid CURV slot at the ext record's index. */
static bool resolve_mod_curve(uint8_t bits, uint32_t curve_index, bool is_sfe,
                              const SS_CustomCurve *curves, size_t curve_count,
                              const SS_CustomCurve **out) {
	*out = NULL;
	if(bits <= 3) return true;
	if(bits != 4 || !is_sfe) return false;
	if(curve_index >= curve_count || curves[curve_index].count == 0) return false;
	*out = &curves[curve_index];
	return true;
}

/* Port of readModulators() for one pmod/imod/DMOD chunk: parse every 10-byte
 * record (dropping the terminal record), judge legality from the raw bytes,
 * then apply the SF2 compat rewrites, and finally resolve SFe extended
 * records (XMOD for DMOD, xdta pmod/imod). The records must exactly match the
 * flagged modulators (record count - 1 == flag count, flags counted even for
 * modulators ignored for another reason); a mismatch means the records cannot
 * be matched, so every flagged modulator is ignored (SFe 4.0 §7.3). */
static SS_Modulator *read_mod_chunk(SS_File *file, bool is_sfe,
                                    const SS_CustomCurve *curves, size_t curve_count,
                                    SS_File *ext_file, size_t *out_count) {
	*out_count = 0;
	if(!file) return NULL;
	size_t n = ss_file_size(file) / 10;
	if(n > 0) n--; /* the terminal record is not a modulator */
	if(n == 0) return NULL;
	SS_Modulator *mods = (SS_Modulator *)calloc(n, sizeof(SS_Modulator));
	bool *flags = (bool *)calloc(n, sizeof(bool));
	if(!mods || !flags) {
		free(mods);
		free(flags);
		*out_count = SS_MOD_CHUNK_OOM;
		return NULL;
	}
	for(size_t m = 0; m < n; m++) {
		SS_Modulator *mod = &mods[m];
		const size_t pos = m * 10;
		mod->source_enum = (uint16_t)ss_file_read_le(file, pos, 2);
		mod->dest_enum = (uint16_t)ss_file_read_le(file, pos + 2, 2);
		mod->transform_amount = read_s16le(file, pos + 4);
		mod->amount_source_enum = (uint16_t)ss_file_read_le(file, pos + 6, 2);
		const uint16_t transform_raw = (uint16_t)ss_file_read_le(file, pos + 8, 2);
		/* SFe: bit 15 flags an extended record (custom curves); the transform is
		 * the lower 15 bits. Elsewhere the whole word is the transform, and bit
		 * 15 makes it an unknown one. */
		flags[m] = is_sfe && (transform_raw & SS_MOD_EXTENDED_FLAG) != 0;
		mod->transform_type = is_sfe ? (transform_raw & (uint16_t)~SS_MOD_EXTENDED_FLAG) : transform_raw;

		/* Mark effect modulators (CC91 reverb / CC93 chorus) */
		/* source_enum bit 7 = is_cc, bits 6-0 = cc_index */
		const bool is_cc = (mod->source_enum & 0x80) != 0;
		const uint8_t idx = mod->source_enum & 0x7F;
		if(is_cc && (idx == SS_MIDCON_REVERB_DEPTH || idx == SS_MIDCON_CHORUS_DEPTH))
			mod->is_effect_modulator = true;
		/* Mark default resonant modulator (cc74, linear bipolar) */
		if(is_cc && idx == SS_MIDCON_FILTER_RESONANCE)
			mod->is_default_resonant_modulator = true;
		/* Mark modulation wheel modulator */
		if(is_cc && idx == SS_MIDCON_MODULATION_WHEEL && (mod->dest_enum == SS_GEN_MOD_LFO_TO_PITCH || mod->dest_enum == SS_GEN_VIB_LFO_TO_PITCH))
			mod->is_mod_wheel_modulator = true;

		/* Ignore modulators with an unknown destination (a reserved number or
		 * one a later version defines), an unknown transform (only linear and
		 * absolute are known), or an illegal source. This judges the raw file
		 * bytes, before the compat rewrites below, which synthesize an SFe-only
		 * modulationDepthRange source. */
		const bool transform_ok = mod->transform_type == 0 || mod->transform_type == 2;
		if(unknown_mod_dest(mod->dest_enum, is_sfe) || !transform_ok ||
		   illegal_mod_source(mod->source_enum, is_sfe) ||
		   illegal_mod_source(mod->amount_source_enum, is_sfe))
			mod->dest_enum = (uint16_t)SS_GEN_INVALID;

		/* SF2 compatibility (sf2_compatibility.ts): the bank model uses full
		 * 0-1000 sends and RPN-5-following vibrato, so scale the file's
		 * default-form modulators to match (and dedup against the defaults).
		 * These conversions apply only to plain SF2 banks: SFe ("sfen") banks
		 * already store full-scale sends and RPN-5-following vibrato, and
		 * converting them inflates sends x5 and modwheel depth x32. */
		if(!is_sfe && mod->transform_type == 0 && mod->amount_source_enum == 0x0 &&
		   ((mod->source_enum == 0x00db && mod->dest_enum == SS_GEN_REVERB_EFFECTS_SEND) ||
		    (mod->source_enum == 0x00dd && mod->dest_enum == SS_GEN_CHORUS_EFFECTS_SEND))) {
			/* fromSF2SendAmount: amount * 5, clamped to [-32768, 1000]. */
			double a = mod->transform_amount * 5.0;
			if(a > 1000.0) a = 1000.0;
			if(a < -32768.0) a = -32768.0;
			mod->transform_amount = a;
		}
		if(!is_sfe && is_cc && idx == SS_MIDCON_MODULATION_WHEEL && mod->amount_source_enum == 0x0 &&
		   (mod->dest_enum == SS_GEN_MOD_LFO_TO_PITCH || mod->dest_enum == SS_GEN_VIB_LFO_TO_PITCH) &&
		   mod->transform_amount >= -1023 && mod->transform_amount <= 1023) {
			/* followModulationDepth: amount * 32, secondary = modulationDepthRange. */
			mod->amount_source_enum = 0x0011;
			mod->transform_amount *= 32.0;
		}
	}

	/* Flagged modulators are counted even when ignored for another reason:
	 * every reader must agree on the number. */
	size_t flagged = 0;
	for(size_t m = 0; m < n; m++) if(flags[m]) flagged++;
	const size_t ext_size = ext_file ? ss_file_size(ext_file) : 0;
	const bool ext_ok = is_sfe && ext_file && ext_size >= SS_XMOD_BYTE_SIZE &&
	                      ext_size % SS_XMOD_BYTE_SIZE == 0 &&
	                      ext_size / SS_XMOD_BYTE_SIZE - 1 == flagged;
	size_t record = 0;
	for(size_t m = 0; m < n; m++) {
		SS_Modulator *mod = &mods[m];
		uint32_t source_curve = 0, amount_curve = 0;
		bool understood = true;
		const bool uses_custom = ((mod->source_enum >> 10) & 0x3F) == 4 ||
		                         ((mod->amount_source_enum >> 10) & 0x3F) == 4;
		if(flags[m]) {
			/* A reader that does not understand why a modulator has a record
			 * ignores it and still consumes the record. */
			if(ext_ok) {
				const size_t rp = record * SS_XMOD_BYTE_SIZE;
				record++;
				source_curve = (uint32_t)ss_file_read_le(ext_file, rp, 4);
				amount_curve = (uint32_t)ss_file_read_le(ext_file, rp + 4, 4);
				/* A later version may give the reserved bytes a meaning. */
				understood = (ss_file_read_le(ext_file, rp + 8, 4) |
				              ss_file_read_le(ext_file, rp + 12, 4)) == 0;
			} else {
				understood = false;
			}
			/* The only reason 4.0 gives a record is a custom curve. */
			if(!uses_custom) understood = false;
		} else if(uses_custom) {
			/* A custom curve needs the flag. */
			understood = false;
		}
		const SS_CustomCurve *primary = NULL, *secondary = NULL;
		if(!resolve_mod_curve((uint8_t)((mod->source_enum >> 10) & 0x3F), source_curve, is_sfe,
		                      curves, curve_count, &primary) ||
		   !resolve_mod_curve((uint8_t)((mod->amount_source_enum >> 10) & 0x3F), amount_curve, is_sfe,
		                      curves, curve_count, &secondary))
			understood = false;
		/* Assigned only when both resolve, so an ignored modulator never links
		 * a curve. */
		if(understood) {
			mod->primary_curve = primary;
			mod->amount_curve = secondary;
		} else {
			mod->dest_enum = (uint16_t)SS_GEN_INVALID;
		}
	}
	free(flags);
	*out_count = n;
	return mods;
}

/* ── Generator reader ────────────────────────────────────────────────────── */

static SS_Generator read_generator(SS_File *file, bool is_sfe) {
	SS_Generator g;
	size_t pos = ss_file_tell(file);
	/* The type reads unsigned. SF2 2.04 §8.1.2: generators unknown to SF2
	 * (above endOper) are ignored, but kept in the array as invalid slots
	 * since the zones index into it. SFe knows the full generator set. */
	const uint16_t t = (uint16_t)ss_file_read_le(file, pos, 2);
	g.type = (!is_sfe && t > (uint16_t)SS_GEN_END_OPER) ? SS_GEN_INVALID : (SS_GeneratorType)t;
	g.value = read_s16le(file, pos + 2);
	return g;
}

/* ── Zone index reader ───────────────────────────────────────────────────── */

typedef struct {
	uint32_t gen_index;
	uint32_t mod_index;
} ZoneIndex;

static ZoneIndex read_zone_index(SS_File *file) {
	ZoneIndex z;
	size_t pos = ss_file_tell(file);
	z.gen_index = (uint16_t)ss_file_read_le(file, pos, 2);
	z.mod_index = (uint16_t)ss_file_read_le(file, pos + 2, 2);
	return z;
}

/* ── Sample header reader (SHDR sub-chunk) ───────────────────────────────── */

/* Drop the generators that only name what a zone points at.
 *
 * sampleID, instrument, keyRange and velRange are not values to be summed
 * into a voice -- they say which sample or instrument the zone selects and
 * over what range it applies.  Upstream routes all four into zone fields
 * and never puts them in the generator list, so they read as zero in a
 * voice's generator set.  The port extracts them into the same fields, so
 * the leftover entries are dropped here to match; kept, they sum into the
 * voice's generators as though they were real parameters. */
static void zone_strip_index_generators(SS_Zone *z) {
	if(!z || !z->generators) return;
	size_t out = 0;
	for(size_t i = 0; i < z->gen_count; i++) {
		const SS_GeneratorType t = z->generators[i].type;
		/* Ranges and indexes have their own zone fields; invalid slots and
		 * unknown generators never reach a voice, and an index MSB anywhere
		 * but next to its index is ignored (SFe 4.0 §7.1.1). */
		if(t == SS_GEN_KEY_RANGE || t == SS_GEN_VEL_RANGE ||
		   t == SS_GEN_SAMPLE_ID || t == SS_GEN_INSTRUMENT ||
		   t == SS_GEN_INVALID || t == SS_GEN_INSTRUMENT_MSB ||
		   t == SS_GEN_SAMPLE_ID_MSB || t >= SS_GEN_COUNT)
			continue;
		z->generators[out++] = z->generators[i];
	}
	z->gen_count = out;
}

static void read_sample_header(SS_File *file, SS_BasicSample *s,
                               uint32_t *out_start, uint32_t *out_end,
                               uint32_t *out_link, uint16_t *out_type,
                               SS_File *xfile, bool useXdta) {
	char name[41];
	size_t pos = ss_file_tell(file);
	ss_file_read_string(file, pos, name, 20);
	name[20] = '\0';
	/* The xdta half continues only a full name; a zero byte ends it
	 * (SFe 4.0, section 5.5). */
	bool cont = useXdta && !memchr(name, 0, 20);
	strncpy(s->name, name, 20);
	if(cont) {
		char xname[21];
		ss_file_read_string(xfile, pos, xname, 20);
		xname[20] = '\0';
		strncpy(s->name + 20, xname, 20);
		s->name[40] = '\0';
	} else {
		s->name[20] = '\0';
	}

	uint32_t sample_start = (uint32_t)ss_file_read_le(file, pos + 20, 4);
	uint32_t sample_end = (uint32_t)ss_file_read_le(file, pos + 24, 4);
	s->loop_start = (uint32_t)ss_file_read_le(file, pos + 28, 4);
	s->loop_end = (uint32_t)ss_file_read_le(file, pos + 32, 4);
	s->sample_rate = (uint32_t)ss_file_read_le(file, pos + 36, 4);
	uint8_t pitch = ss_file_read_u8(file, pos + 40);
	s->original_key = (pitch > 127) ? 60 : pitch;
	s->pitch_correction = read_s8(file, pos + 41);

	*out_link = (uint16_t)ss_file_read_le(file, pos + 42, 2);
	if(useXdta)
		*out_link |= (uint32_t)ss_file_read_le(xfile, pos + 42, 2) * 65536;

	*out_type = (uint16_t)ss_file_read_le(file, pos + 44, 2);

	*out_start = sample_start;
	*out_end = sample_end;
}

/* ── Main SF2 loader ─────────────────────────────────────────────────────── */

SS_SoundBank *ss_soundfont_load(SS_File *main_file, bool riff64) {
	const size_t size_size = riff64 ? 8 : 4;
	SS_SoundBank *bank = ss_soundbank_new();
	if(!bank) return NULL;

	SS_File *smpl_data = NULL;
	SS_File *sm24_data = NULL;

	/* All owned by the failure path once allocated. */
	SS_Generator *pgens = NULL, *igens = NULL;
	SS_Modulator *pmods = NULL, *imods = NULL;
	ZoneIndex *pbags = NULL, *ibags = NULL;

	SS_RIFFChunk riff;
	SS_RIFFChunk info_chunk;
	SS_RIFFChunk xdta;
	SS_RIFFChunk isfe;
	SS_RIFFChunk sdta;
	SS_RIFFChunk pdta;
	memset(&riff, 0, sizeof(SS_RIFFChunk));
	memset(&info_chunk, 0, sizeof(SS_RIFFChunk));
	memset(&xdta, 0, sizeof(SS_RIFFChunk));
	memset(&isfe, 0, sizeof(SS_RIFFChunk));
	memset(&sdta, 0, sizeof(SS_RIFFChunk));
	memset(&pdta, 0, sizeof(SS_RIFFChunk));

	SS_RIFFChunk phdr_c, pbag_c, pmod_c, pgen_c;
	SS_RIFFChunk inst_c, ibag_c, imod_c, igen_c;
	SS_RIFFChunk shdr_c;
	memset(&phdr_c, 0, sizeof(SS_RIFFChunk));
	memset(&pbag_c, 0, sizeof(SS_RIFFChunk));
	memset(&pmod_c, 0, sizeof(SS_RIFFChunk));
	memset(&pgen_c, 0, sizeof(SS_RIFFChunk));
	memset(&inst_c, 0, sizeof(SS_RIFFChunk));
	memset(&ibag_c, 0, sizeof(SS_RIFFChunk));
	memset(&imod_c, 0, sizeof(SS_RIFFChunk));
	memset(&igen_c, 0, sizeof(SS_RIFFChunk));
	memset(&shdr_c, 0, sizeof(SS_RIFFChunk));

	SS_RIFFChunk xphdr_c, xpbag_c, xpmod_c, xpgen_c;
	SS_RIFFChunk xinst_c, xibag_c, ximod_c, xigen_c;
	SS_RIFFChunk xshdr_c;
	memset(&xphdr_c, 0, sizeof(SS_RIFFChunk));
	memset(&xpbag_c, 0, sizeof(SS_RIFFChunk));
	memset(&xpmod_c, 0, sizeof(SS_RIFFChunk));
	memset(&xpgen_c, 0, sizeof(SS_RIFFChunk));
	memset(&xinst_c, 0, sizeof(SS_RIFFChunk));
	memset(&xibag_c, 0, sizeof(SS_RIFFChunk));
	memset(&ximod_c, 0, sizeof(SS_RIFFChunk));
	memset(&xigen_c, 0, sizeof(SS_RIFFChunk));
	memset(&xshdr_c, 0, sizeof(SS_RIFFChunk));

	/* Start at the beginning */
	ss_file_seek(main_file, 0);

	/* Read top-level RIFF chunk */
	if(!ss_riff_read_chunk(main_file, &riff, true, riff64)) goto fail;

	bool is_sf2pack = false;
	char type_id[5];
	ss_file_read_string(riff.file, 0, type_id, 4);
	if(strncmp(type_id, "sfpk", 4) == 0)
		is_sf2pack = true;
	else if(strncmp(type_id, "sfbk", 4) != 0 &&
	        strncmp(type_id, "sfen", 4) != 0)
		goto fail;
	const bool is_sfe_type = strncmp(type_id, "sfen", 4) == 0;
	/* 64-bit chunk sizes (RIFS) are only defined for SFe (spec 3.1). */
	if(riff64 && !is_sfe_type) goto fail;

	/* SFe custom curves (CURV) and extended default-modulator records (XMOD). */
	SS_RIFFChunk curv_c, xmod_c, dmod_c;
	memset(&curv_c, 0, sizeof(SS_RIFFChunk));
	memset(&xmod_c, 0, sizeof(SS_RIFFChunk));
	memset(&dmod_c, 0, sizeof(SS_RIFFChunk));

	/* A second DMOD, XMOD, CURV or xdta makes an SFe file invalid (spec 4.2);
	 * in an SF2 file the last one wins as before. */
	bool dmod_seen = false, curv_seen = false, xmod_seen = false, xdta_seen = false;
	bool duplicate_chunk = false;

	/* ── INFO chunk ─────────────────────────────────────────────────────── */
	if(!ss_riff_read_chunk(riff.file, &info_chunk, false, riff64)) goto fail;
	if(strncasecmp(info_chunk.header, "list", 4) != 0) goto fail;

	char info_id[5];
	ss_file_read_string(info_chunk.file, 0, info_id, 4);
	if(strcmp(info_id, "INFO") != 0) goto fail;
	/* Should be "INFO" */

	while(ss_file_remaining(info_chunk.file) >= (8 + size_size)) {
		SS_RIFFChunk sub;
		if(!ss_riff_read_chunk(info_chunk.file, &sub, false, riff64)) break;
		if(strcmp(sub.header, "INAM") == 0 || strcmp(sub.header, "inam") == 0) {
			size_t n = ss_file_remaining(sub.file) < 256 ? ss_file_remaining(sub.file) : 256;
			ss_file_read_string(sub.file, 0, bank->name, n);
			bank->name[n] = '\0';
		} else if(strcmp(sub.header, "isng") == 0 || strcmp(sub.header, "ISNG") == 0) {
			size_t n = ss_file_remaining(sub.file) < 256 ? ss_file_remaining(sub.file) : 256;
			ss_file_read_string(sub.file, 0, bank->sound_engine, n);
		} else if(strcmp(sub.header, "ISFT") == 0 || strcmp(sub.header, "isft") == 0) {
			size_t n = ss_file_remaining(sub.file) < 256 ? ss_file_remaining(sub.file) : 256;
			ss_file_read_string(sub.file, 0, bank->software, n);
		} else if(strcmp(sub.header, "ifil") == 0) {
			bank->version.major = (uint16_t)ss_file_read_le(sub.file, 0, 2);
			bank->version.minor = (uint16_t)ss_file_read_le(sub.file, 2, 2);
		} else if(strcmp(sub.header, "DMOD") == 0) {
			/* Custom default modulators; read after the curves are known. */
			if(dmod_seen) duplicate_chunk = true;
			dmod_seen = true;
			dmod_c = sub;
			sub.file = NULL;
		} else if(strcmp(sub.header, "CURV") == 0) {
			if(curv_seen) duplicate_chunk = true;
			curv_seen = true;
			curv_c = sub;
			sub.file = NULL;
		} else if(strcmp(sub.header, "XMOD") == 0) {
			if(xmod_seen) duplicate_chunk = true;
			xmod_seen = true;
			xmod_c = sub;
			sub.file = NULL;
		} else if(strcmp(sub.header, "LIST") == 0) {
			// possible xdta
			char list_id[5];
			ss_file_read_string(sub.file, 0, list_id, 4);
			if(strcmp(list_id, "xdta") == 0) {
				if(xdta_seen) duplicate_chunk = true;
				xdta_seen = true;
				xdta = sub;
				sub.file = NULL;
			} else if(strcmp(list_id, "ISFe") == 0) {
				isfe = sub;
				sub.file = NULL;
			}
		}
		ss_riff_close_chunk(&sub);
	}

	ss_riff_close_chunk(&info_chunk);

	/* Generators and modulator destinations above endOper are only read from
	 * SFe 4 banks; sfen files below version 4 used other generator numbers,
	 * so they are read as SF2, and above version 4 the file cannot be read
	 * at all. A duplicate control chunk rejects the whole SFe bank. */
	const bool is_sfe = is_sfe_type && bank->version.major >= 4;
	if(is_sfe && duplicate_chunk) goto fail;
	if(is_sfe_type && bank->version.major > 4) goto fail;

	/* SFe custom curves, then the default modulators (which may index them). */
	size_t curve_count = 0;
	SS_CustomCurve *curves = NULL;
	if(is_sfe && curv_c.file) {
		bool curves_ok = false;
		curves = read_curves(curv_c.file, &curve_count, &curves_ok);
		bank->custom_curves = curves;
		bank->custom_curve_count = curve_count;
		if(!curves_ok) goto fail; /* the chunk's sizes do not add up */
	}
	/* A DMOD that is not a whole number of 10-byte records is malformed: an
	 * SFe file is rejected (spec 7.3), an SF2 file reads as if it had no
	 * DMOD at all (spec 9.2). */
	if(dmod_c.file && ss_file_size(dmod_c.file) % 10 != 0) {
		if(is_sfe) goto fail;
		ss_riff_close_chunk(&dmod_c);
	}
	if(dmod_c.file) {
		size_t dmod_count = 0;
		bank->default_modulators = read_mod_chunk(dmod_c.file, is_sfe, curves, curve_count,
		                                          xmod_c.file, &dmod_count);
		if(dmod_count == SS_MOD_CHUNK_OOM) goto fail;
		bank->default_mod_count = dmod_count;
		/* An SFe bank always carries its list, even an empty one. */
		bank->custom_default_modulators = true;
	} else if(is_sfe) {
		goto fail; /* the default modulators (DMOD) are missing */
	}

	/* ── sdta chunk (sample data) ────────────────────────────────────────── */
	if(!ss_riff_read_chunk(riff.file, &sdta, false, riff64)) goto fail;

	/* smpl chunk is inside sdta */
	char sdta_id[5];
	ss_file_read_string(sdta.file, 0, sdta_id, 4);
	if(strcmp(sdta_id, "sdta") != 0) goto fail;

	while(ss_file_remaining(sdta.file) >= (8 + size_size)) {
		SS_RIFFChunk sub;
		if(!ss_riff_read_chunk(sdta.file, &sub, false, riff64)) break;
		if(strcmp(sub.header, "smpl") == 0) {
			if(is_sf2pack) {
#if defined(SS_HAVE_LIBVORBISFILE) || defined(SS_HAVE_LIBFLAC)
				/* SF2Pack: smpl is a single Ogg Vorbis stream covering all samples */
				/* We decode it and get a Float32 array */
				/* For now, copy raw compressed data; decode lazily */
				smpl_data = sub.file;
				sub.file = NULL;
#else
				goto fail;
#endif
			} else {
				smpl_data = sub.file;
				sub.file = NULL;
			}
		} else if(strcmp(sub.header, "sm24") == 0) {
			sm24_data = sub.file;
			sub.file = NULL;
		}
		ss_riff_close_chunk(&sub);
	}

	ss_riff_close_chunk(&sdta);

	/* ── pdta chunk (preset/instrument/sample headers) ───────────────────── */
	if(!ss_riff_read_chunk(riff.file, &pdta, false, riff64)) goto fail;
	char pdta_id[5];
	ss_file_read_string(pdta.file, 0, pdta_id, 4);
	if(strcmp(pdta_id, "pdta") != 0) goto fail;

	/* Collect all sub-chunks of pdta */
	while(ss_file_remaining(pdta.file) >= (8 + size_size)) {
		SS_RIFFChunk sub;
		if(!ss_riff_read_chunk(pdta.file, &sub, false, riff64)) break;
		if(strcmp(sub.header, "phdr") == 0)
			phdr_c = sub;
		else if(strcmp(sub.header, "pbag") == 0)
			pbag_c = sub;
		else if(strcmp(sub.header, "pmod") == 0)
			pmod_c = sub;
		else if(strcmp(sub.header, "pgen") == 0)
			pgen_c = sub;
		else if(strcmp(sub.header, "inst") == 0)
			inst_c = sub;
		else if(strcmp(sub.header, "ibag") == 0)
			ibag_c = sub;
		else if(strcmp(sub.header, "imod") == 0)
			imod_c = sub;
		else if(strcmp(sub.header, "igen") == 0)
			igen_c = sub;
		else if(strcmp(sub.header, "shdr") == 0)
			shdr_c = sub;
		else
			ss_riff_close_chunk(&sub);
	}

	/* The xdta sub-chunks are positional: phdr, pbag, pmod, pgen, inst, ibag,
	 * imod, igen, shdr (the pdta order repeated). It only counts when all nine
	 * are present, named as expected, and the list-shaped ones have exactly
	 * the pdta chunk's size; otherwise the whole xdta is ignored. */
	static const char *const xhydra_want[9] = {
		"phdr", "pbag", "pmod", "pgen", "inst", "ibag", "imod", "igen", "shdr"
	};
	static const bool xhydra_same_size[9] = {
		true, true, false, false, true, true, false, false, true
	};
	const SS_RIFFChunk *const pdta_hydra[9] = {
		&phdr_c, &pbag_c, &pmod_c, &pgen_c, &inst_c, &ibag_c, &imod_c, &igen_c, &shdr_c
	};
	SS_RIFFChunk *const x_hydra[9] = {
		&xphdr_c, &xpbag_c, &xpmod_c, &xpgen_c, &xinst_c, &xibag_c, &ximod_c, &xigen_c, &xshdr_c
	};
	size_t x_read = 0;
	while(x_read < 9 && ss_file_remaining(xdta.file) >= (8 + size_size)) {
		SS_RIFFChunk sub;
		if(!ss_riff_read_chunk(xdta.file, &sub, false, riff64)) break;
		*x_hydra[x_read++] = sub;
	}
	bool xdta_sound = x_read == 9;
	for(size_t i = 0; xdta_sound && i < 9; i++) {
		if(strncasecmp(x_hydra[i]->header, xhydra_want[i], 4) != 0 ||
		   (xhydra_same_size[i] &&
		    ss_file_size(x_hydra[i]->file) != ss_file_size(pdta_hydra[i]->file)))
			xdta_sound = false;
	}
	if(!xdta_sound) {
		for(size_t i = 0; i < x_read; i++)
			ss_riff_close_chunk(x_hydra[i]);
	}

	/* ── Parse generators ────────────────────────────────────────── */
	size_t pgen_count = ss_file_size(pgen_c.file) / 4;
	pgens = (SS_Generator *)malloc((pgen_count + 1) * sizeof(SS_Generator));
	if(!pgens && pgen_count > 0) goto fail_mods;
	for(size_t i = 0; i < pgen_count; i++)
		pgens[i] = read_generator(pgen_c.file, is_sfe);

	size_t igen_count = ss_file_size(igen_c.file) / 4;
	igens = (SS_Generator *)malloc((igen_count + 1) * sizeof(SS_Generator));
	if(!igens && igen_count > 0) goto fail_mods;
	for(size_t i = 0; i < igen_count; i++)
		igens[i] = read_generator(igen_c.file, is_sfe);

	/* ── Parse modulators ────────────────────────────────────────── */
	size_t pmod_count = 0;
	pmods = read_mod_chunk(pmod_c.file, is_sfe, curves, curve_count, xpmod_c.file, &pmod_count);
	if(pmod_count == SS_MOD_CHUNK_OOM) goto fail_mods;

	size_t imod_count = 0;
	imods = read_mod_chunk(imod_c.file, is_sfe, curves, curve_count, ximod_c.file, &imod_count);
	if(imod_count == SS_MOD_CHUNK_OOM) goto fail_mods;

	/* ── Parse zone index arrays (pbag / ibag) ───────────────────────── */
	size_t pbag_count = ss_file_size(pbag_c.file) / 4;
	pbags = (ZoneIndex *)malloc((pbag_count + 1) * sizeof(ZoneIndex));
	if(!pbags && pbag_count > 0) goto fail_bags;
	for(size_t i = 0; i < pbag_count; i++) {
		pbags[i] = read_zone_index(pbag_c.file);
	}

	size_t xpbag_count = ss_file_size(xpbag_c.file) / 4;
	if(xpbag_count && xpbag_count == pbag_count) {
		for(size_t i = 0; i < pbag_count; i++) {
			ZoneIndex xp = read_zone_index(xpbag_c.file);
			pbags[i].gen_index |= xp.gen_index * 65536;
			pbags[i].mod_index |= xp.mod_index * 65536;
		}
	}

	size_t ibag_count = ss_file_size(ibag_c.file) / 4;
	ibags = (ZoneIndex *)malloc((ibag_count + 1) * sizeof(ZoneIndex));
	if(!ibags && ibag_count > 0) goto fail_bags;
	for(size_t i = 0; i < ibag_count; i++)
		ibags[i] = read_zone_index(ibag_c.file);

	size_t xibag_count = ss_file_size(xibag_c.file) / 4;
	if(xibag_count && xibag_count == ibag_count) {
		for(size_t i = 0; i < ibag_count; i++) {
			ZoneIndex xi = read_zone_index(xibag_c.file);
			ibags[i].gen_index |= xi.gen_index * 65536;
			ibags[i].mod_index |= xi.mod_index * 65536;
		}
	}

	/* ── Parse samples (shdr) ────────────────────────────────────────────── */
	size_t shdr_entry_size = 46; /* SF2 spec */
	size_t n_samples = ss_file_size(shdr_c.file) / shdr_entry_size;
	if(n_samples > 0) n_samples--; /* Remove EOS sentinel */

	bank->samples = (SS_BasicSample *)calloc(n_samples, sizeof(SS_BasicSample));
	bank->sample_count = n_samples;
	if(!bank->samples && n_samples > 0) goto fail_bags;

	bool has_xsamples = false;
	size_t n_xsamples = ss_file_size(xshdr_c.file) / shdr_entry_size;
	if(n_xsamples > 0) n_xsamples--; /* Remove EOS sentinel */
	if(n_xsamples && n_xsamples == n_samples) has_xsamples = true;

	uint32_t *sample_starts = (uint32_t *)malloc(n_samples * sizeof(uint32_t));
	uint32_t *sample_ends = (uint32_t *)malloc(n_samples * sizeof(uint32_t));
	uint32_t *sample_links = (uint32_t *)malloc(n_samples * sizeof(uint32_t));
	if((!sample_starts || !sample_ends || !sample_links) && n_samples > 0) {
		free(sample_starts);
		free(sample_ends);
		free(sample_links);
		goto fail_bags;
	}

	for(size_t i = 0; i < n_samples; i++) {
		uint16_t stype;
		read_sample_header(shdr_c.file, &bank->samples[i],
		                   &sample_starts[i], &sample_ends[i],
		                   &sample_links[i], &stype,
		                   xshdr_c.file, has_xsamples);
		bool compressed = (stype & SS_SF3_COMPRESSED_FLAG) != 0;
		bank->samples[i].sample_type = (SS_SampleType)(stype & ~SS_SF3_COMPRESSED_FLAG);
		bank->samples[i].is_compressed = compressed;
		bank->samples[i].owns_raw_data = true;
		bank->samples[i].is_sf2pack = false;
		bank->samples[i].mutex = ss_mutex_create();

		if(ss_file_size(smpl_data) > 0) {
			if(compressed) {
				/* SF3: reference compressed data slice, decode later */
				uint32_t byte_start = sample_starts[i];
				uint32_t byte_end = sample_ends[i];
				size_t clen = (byte_end > byte_start) ? (byte_end - byte_start) : 0;
				size_t offset = byte_start;
				if(offset < ss_file_size(smpl_data) && offset + clen <= ss_file_size(smpl_data)) {
					bank->samples[i].audio_file = ss_file_slice(smpl_data, byte_start, clen);
					bank->samples[i].audio_file_type = SS_SMPLT_COMPRESSED;
					bank->samples[i].audio_file_sample_offset = 0;
					bank->samples[i].audio_file_sample_count = ~0ULL;
				}
			} else if(!is_sf2pack) {
				/* SF2: process raw s16le slice later */
				uint32_t sample_start = sample_starts[i];
				uint32_t byte_start = sample_start * 2;
				uint32_t byte_end = sample_ends[i] * 2;
				if(byte_end > ss_file_size(smpl_data)) byte_end = (uint32_t)ss_file_size(smpl_data);
				size_t slen = (byte_end > byte_start) ? (byte_end - byte_start) : 0;
				bank->samples[i].audio_file = ss_file_slice(smpl_data, byte_start, slen);
				bank->samples[i].loop_start -= sample_start;
				bank->samples[i].loop_end -= sample_start;
				if(ss_file_size(sm24_data) > 0) {
					/* 24-bit extension */
					byte_start /= 2;
					slen /= 2;
					bank->samples[i].audio_file_sm24 = ss_file_slice(sm24_data, byte_start, slen);
					bank->samples[i].audio_file_type = SS_SMPLT_SPLIT_24BIT;
				} else {
					bank->samples[i].audio_file_type = SS_SMPLT_16BIT;
					bank->samples[i].audio_file_block_align = 2;
				}
			} else {
				/* SF2Pack: globally compressed to a single chunk, decode to float later */
				uint32_t byte_start = sample_starts[i];
				uint32_t byte_end = sample_ends[i];

				bank->samples[i].audio_file = ss_file_dup(smpl_data);
				bank->samples[i].audio_file_type = SS_SMPLT_COMPRESSED;
				bank->samples[i].audio_file_sample_offset = byte_start;
				bank->samples[i].audio_file_sample_count = byte_end - byte_start;

				/* Ugh! Absolute sample counts! */
				bank->samples[i].loop_start -= byte_start;
				bank->samples[i].loop_end -= byte_start;
			}
		}
	}

	ss_file_close(smpl_data);
	ss_file_close(sm24_data);
	smpl_data = NULL;
	sm24_data = NULL;

	/* Fix sample loop points and link stereo pairs */
	for(size_t i = 0; i < n_samples; i++) {
		uint32_t link_idx = sample_links[i];
		SS_SampleType st = bank->samples[i].sample_type;
		if((st == SS_SAMPLE_TYPE_LEFT || st == SS_SAMPLE_TYPE_RIGHT) &&
		   link_idx < n_samples && link_idx != i) {
			bank->samples[i].linked_sample = &bank->samples[link_idx];
		}
	}
	free(sample_starts);
	free(sample_ends);
	free(sample_links);

	/* ── Parse instruments (inst) ────────────────────────────────────────── */
	size_t n_insts = ss_file_size(inst_c.file) / 22;
	if(n_insts > 0) n_insts--; /* EOS */
	bank->instruments = (SS_BasicInstrument *)calloc(n_insts, sizeof(SS_BasicInstrument));
	bank->instrument_count = n_insts;
	if(!bank->instruments && n_insts > 0) goto fail_bags;

	bool has_xinsts = false;
	size_t n_xinsts = ss_file_size(xinst_c.file) / 22;
	if(n_xinsts > 0) n_xinsts--; /* EOS */
	if(n_xinsts && n_xinsts == n_insts) has_xinsts = true;

	uint32_t *inst_bag_indexes = (uint32_t *)malloc((n_insts + 1) * sizeof(uint32_t));
	if(!inst_bag_indexes && n_insts > 0) goto fail_bags;

	for(size_t i = 0, pos = 0; i <= n_insts; i++) {
		char iname[41];
		ss_file_read_string(inst_c.file, pos, iname, 20);
		bool cont_name = has_xinsts && !memchr(iname, 0, 20);
		if(cont_name)
			ss_file_read_string(xinst_c.file, pos, iname + 20, 20);
		uint32_t bag_idx = ss_file_read_le16(inst_c.file, pos + 20);
		if(has_xinsts)
			bag_idx |= (uint32_t)ss_file_read_le16(xinst_c.file, pos + 20) * 65536;
		pos += 22;
		if(i < n_insts) {
			const int namelen = cont_name ? 40 : 20;
			strncpy(bank->instruments[i].name, iname, namelen);
			bank->instruments[i].name[namelen] = '\0';
		}
		inst_bag_indexes[i] = bag_idx;
	}

	/* Fill instrument zones.
	 * The first sampleID generator ends the zone's generators and yields the
	 * sample index (extended by a preceding sampleIDMSB generator); zones with
	 * an out-of-range index are dropped, and a zone without sampleID is only
	 * valid as the first zone (global). */
	for(size_t ii = 0; ii < n_insts; ii++) {
		uint32_t bag_start = inst_bag_indexes[ii];
		uint32_t bag_end = inst_bag_indexes[ii + 1];
		int zone_count = (int)bag_end - (int)bag_start;
		if(zone_count <= 0) continue;

		SS_InstrumentZone *new_zones = (SS_InstrumentZone *)calloc(
		(size_t)zone_count, sizeof(SS_InstrumentZone));
		if(!new_zones) continue;
		int out_zones = 0;

		for(int zi = 0; zi < zone_count; zi++) {
			uint32_t bag_idx = (uint32_t)(bag_start + zi);
			uint32_t gs = ibags[bag_idx].gen_index;
			uint32_t ge = (bag_idx + 1 < ibag_count) ? ibags[bag_idx + 1].gen_index : (uint32_t)igen_count;
			uint32_t ms = ibags[bag_idx].mod_index;
			uint32_t me = (bag_idx + 1 < ibag_count) ? ibags[bag_idx + 1].mod_index : (uint32_t)imod_count;
			if(ge > (uint32_t)igen_count) ge = (uint32_t)igen_count;
			if(me > (uint32_t)imod_count) me = (uint32_t)imod_count;
			if(gs > ge) gs = ge;
			if(ms > me) ms = me;

			uint32_t gen_end = ge;
			uint32_t sample_index = 0xFFFFFFFF;
			for(uint32_t g = gs; g < ge; g++) {
				if(igens[g].type == SS_GEN_SAMPLE_ID) {
					uint32_t msb = (g > gs && igens[g - 1].type == SS_GEN_SAMPLE_ID_MSB)
						? (uint32_t)(uint16_t)igens[g - 1].value : 0;
					sample_index = msb * 65536 + (uint32_t)(uint16_t)igens[g].value;
					gen_end = g + 1;
					break;
				}
			}

			if(sample_index == 0xFFFFFFFF) {
				if(zi != 0) continue;
				/* Parse global zone */
				SS_Zone *gz = &bank->instruments[ii].global_zone;
				gz->gen_count = ge - gs;
				gz->generators = (SS_Generator *)malloc(gz->gen_count * sizeof(SS_Generator));
				if(gz->generators) memcpy(gz->generators, igens + gs, gz->gen_count * sizeof(SS_Generator));
				zone_strip_index_generators(gz);
				gz->mod_count = me - ms;
				gz->modulators = (SS_Modulator *)malloc(gz->mod_count * sizeof(SS_Modulator));
				if(gz->modulators) memcpy(gz->modulators, imods + ms, gz->mod_count * sizeof(SS_Modulator));
				gz->key_range_min = -1;
				gz->key_range_max = -1;
				gz->vel_range_min = -1;
				gz->vel_range_max = -1;
				continue;
			}
			if(sample_index >= bank->sample_count) continue;

			SS_InstrumentZone *iz = &new_zones[out_zones++];
			iz->base.key_range_min = -1;
			iz->base.key_range_max = 127;
			iz->base.vel_range_min = -1;
			iz->base.vel_range_max = 127;

			/* Parse generators; watch for keyRange / velRange */
			iz->base.gen_count = gen_end - gs;
			iz->base.generators = (SS_Generator *)malloc(iz->base.gen_count * sizeof(SS_Generator));
			if(iz->base.generators) {
				memcpy(iz->base.generators, igens + gs, iz->base.gen_count * sizeof(SS_Generator));
				for(size_t g = 0; g < iz->base.gen_count; g++) {
					SS_Generator *gen = &iz->base.generators[g];
					if(gen->type == SS_GEN_KEY_RANGE) {
						iz->base.key_range_min = gen->value & 0xFF;
						iz->base.key_range_max = (gen->value >> 8) & 0xFF;
					} else if(gen->type == SS_GEN_VEL_RANGE) {
						iz->base.vel_range_min = gen->value & 0xFF;
						iz->base.vel_range_max = (gen->value >> 8) & 0xFF;
					}
				}
			}

			zone_strip_index_generators(&iz->base);

			iz->sample = (SS_BasicSample *)malloc(sizeof(SS_BasicSample));
			if(iz->sample) {
				*iz->sample = bank->samples[sample_index];
				/* Duplicate the compressed data, if necessary */
				if(iz->sample->audio_file) {
					iz->sample->audio_file = ss_file_dup(iz->sample->audio_file);
				}
				if(iz->sample->compressed_data) {
					iz->sample->compressed_data = (uint8_t *)malloc(iz->sample->compressed_data_length);
					if(iz->sample->compressed_data)
						memcpy(iz->sample->compressed_data, bank->samples[sample_index].compressed_data, iz->sample->compressed_data_length);
				}
				if(iz->sample->mutex) {
					/* It can have its own mutex */
					iz->sample->mutex = ss_mutex_create();
				}
				iz->sample->owns_raw_data = !!iz->sample->compressed_data || !!iz->sample->audio_file || !!iz->sample->mutex;
			}

			/* Parse modulators */
			iz->base.mod_count = me - ms;
			iz->base.modulators = (SS_Modulator *)malloc(iz->base.mod_count * sizeof(SS_Modulator));
			if(iz->base.modulators)
				memcpy(iz->base.modulators, imods + ms, iz->base.mod_count * sizeof(SS_Modulator));
		}

		if(out_zones > 0) {
			bank->instruments[ii].zones = new_zones;
			bank->instruments[ii].zone_count = (size_t)out_zones;
		} else {
			free(new_zones);
		}
	}
	free(inst_bag_indexes);

	/* ── Parse presets (phdr) ────────────────────────────────────────────── */
	size_t n_presets = ss_file_size(phdr_c.file) / 38;
	if(n_presets > 0) n_presets--; /* EOP sentinel */
	bank->presets = (SS_BasicPreset *)calloc(n_presets, sizeof(SS_BasicPreset));
	bank->preset_count = n_presets;
	if(!bank->presets && n_presets > 0) goto fail_bags;

	uint32_t *preset_bag_indexes = (uint32_t *)malloc((n_presets + 1) * sizeof(uint32_t));
	if(!preset_bag_indexes && n_presets > 0) goto fail_bags;

	bool has_xpresets = false;
	size_t n_xpresets = ss_file_size(xphdr_c.file) / 38;
	if(n_xpresets > 0) n_xpresets--; /* EOP sentinel */
	if(n_xpresets && n_xpresets == n_presets) has_xpresets = true;

	for(size_t pi = 0, pos = 0; pi <= n_presets; pi++) {
		char pname[41];
		ss_file_read_string(phdr_c.file, pos, pname, 20);
		bool cont_name = has_xpresets && !memchr(pname, 0, 20);
		if(cont_name)
			ss_file_read_string(xphdr_c.file, pos, pname + 20, 20);
		uint16_t preset_num = ss_file_read_le16(phdr_c.file, pos + 20);
		uint16_t bank_num = ss_file_read_le16(phdr_c.file, pos + 22);

		uint32_t bag_idx = ss_file_read_le16(phdr_c.file, pos + 24);
		if(has_xpresets)
			bag_idx |= (uint32_t)ss_file_read_le16(xphdr_c.file, pos + 24) * 65536;

		uint32_t library = ss_file_read_le32(phdr_c.file, pos + 26);
		uint32_t genre = ss_file_read_le32(phdr_c.file, pos + 30);
		uint32_t morphology = ss_file_read_le32(phdr_c.file, pos + 34);

		pos += 38;

		if(pi < n_presets) {
			SS_BasicPreset *p = &bank->presets[pi];
			const int namelen = cont_name ? 40 : 20;
			strncpy(p->name, pname, namelen);
			p->name[namelen] = '\0';
			p->program = (uint8_t)preset_num;
			p->bank_msb = bank_num & 0x7f;
			p->bank_lsb = (bank_num >> 8) & 0x7f;
			p->library = library;
			p->genre = genre;
			p->morphology = morphology;
			p->parent_bank = bank;
			/* GM drum kit: bank 128 */
			p->is_gm_gs_drum = (bank_num & 0x80) > 0;
		}
		preset_bag_indexes[pi] = bag_idx;
	}

	/* Fill preset zones.
	 * The first instrument generator ends the zone's generators and yields the
	 * instrument index (extended by a preceding instrumentMSB generator); zones
	 * with an out-of-range index are dropped, and a zone without instrument is
	 * only valid as the first zone (global). */
	for(size_t pi = 0; pi < n_presets; pi++) {
		uint32_t bag_start = preset_bag_indexes[pi];
		uint32_t bag_end = preset_bag_indexes[pi + 1];
		int zone_count = (int)bag_end - (int)bag_start;
		if(zone_count <= 0) continue;

		SS_PresetZone *new_zones = (SS_PresetZone *)calloc(
		(size_t)zone_count, sizeof(SS_PresetZone));
		if(!new_zones) continue;
		int out_zones = 0;

		for(int zi = 0; zi < zone_count; zi++) {
			uint32_t bag_idx = (uint32_t)(bag_start + zi);
			uint32_t gs = pbags[bag_idx].gen_index;
			uint32_t ge = (bag_idx + 1 < pbag_count) ? pbags[bag_idx + 1].gen_index : (uint32_t)pgen_count;
			uint32_t ms = pbags[bag_idx].mod_index;
			uint32_t me = (bag_idx + 1 < pbag_count) ? pbags[bag_idx + 1].mod_index : (uint32_t)pmod_count;
			if(ge > (uint32_t)pgen_count) ge = (uint32_t)pgen_count;
			if(me > (uint32_t)pmod_count) me = (uint32_t)pmod_count;
			if(gs > ge) gs = ge;
			if(ms > me) ms = me;

			uint32_t gen_end = ge;
			uint32_t inst_index = 0xFFFFFFFF;
			for(uint32_t g = gs; g < ge; g++) {
				if(pgens[g].type == SS_GEN_INSTRUMENT) {
					uint32_t msb = (g > gs && pgens[g - 1].type == SS_GEN_INSTRUMENT_MSB)
						? (uint32_t)(uint16_t)pgens[g - 1].value : 0;
					inst_index = msb * 65536 + (uint32_t)(uint16_t)pgens[g].value;
					gen_end = g + 1;
					break;
				}
			}

			if(inst_index == 0xFFFFFFFF) {
				if(zi != 0) continue;
				/* Parse global zone */
				SS_Zone *gz = &bank->presets[pi].global_zone;
				gz->gen_count = ge - gs;
				gz->generators = (SS_Generator *)malloc(gz->gen_count * sizeof(SS_Generator));
				if(gz->generators) memcpy(gz->generators, pgens + gs, gz->gen_count * sizeof(SS_Generator));
				zone_strip_index_generators(gz);
				gz->mod_count = me - ms;
				gz->modulators = (SS_Modulator *)malloc(gz->mod_count * sizeof(SS_Modulator));
				if(gz->modulators) memcpy(gz->modulators, pmods + ms, gz->mod_count * sizeof(SS_Modulator));
				gz->key_range_min = -1;
				gz->key_range_max = -1;
				gz->vel_range_min = -1;
				gz->vel_range_max = -1;
				continue;
			}
			if(inst_index >= bank->instrument_count) continue;

			SS_PresetZone *pz = &new_zones[out_zones++];
			pz->base.key_range_min = -1;
			pz->base.key_range_max = 127;
			pz->base.vel_range_min = -1;
			pz->base.vel_range_max = 127;

			pz->base.gen_count = gen_end - gs;
			pz->base.generators = (SS_Generator *)malloc(pz->base.gen_count * sizeof(SS_Generator));
			if(pz->base.generators) {
				memcpy(pz->base.generators, pgens + gs, pz->base.gen_count * sizeof(SS_Generator));
				for(size_t g = 0; g < pz->base.gen_count; g++) {
					SS_Generator *gen = &pz->base.generators[g];
					if(gen->type == SS_GEN_KEY_RANGE) {
						pz->base.key_range_min = gen->value & 0xFF;
						pz->base.key_range_max = (gen->value >> 8) & 0xFF;
					} else if(gen->type == SS_GEN_VEL_RANGE) {
						pz->base.vel_range_min = gen->value & 0xFF;
						pz->base.vel_range_max = (gen->value >> 8) & 0xFF;
					}
				}
			}
			zone_strip_index_generators(&pz->base);

			pz->instrument = &bank->instruments[inst_index];

			pz->base.mod_count = me - ms;
			pz->base.modulators = (SS_Modulator *)malloc(pz->base.mod_count * sizeof(SS_Modulator));
			if(pz->base.modulators)
				memcpy(pz->base.modulators, pmods + ms, pz->base.mod_count * sizeof(SS_Modulator));
		}

		if(out_zones > 0) {
			bank->presets[pi].zones = new_zones;
			bank->presets[pi].zone_count = (size_t)out_zones;
		} else {
			free(new_zones);
		}
	}
	free(preset_bag_indexes);

	/* Cleanup temporary arrays */
	free(pgens);
	free(igens);
	free(pmods);
	free(imods);
	free(pbags);
	free(ibags);

	/* Cleanup RIFF chunks */
	ss_riff_close_chunk(&riff);
	ss_riff_close_chunk(&info_chunk);
	ss_riff_close_chunk(&xdta);
	ss_riff_close_chunk(&isfe);
	ss_riff_close_chunk(&curv_c);
	ss_riff_close_chunk(&xmod_c);
	ss_riff_close_chunk(&dmod_c);
	ss_riff_close_chunk(&sdta);
	ss_riff_close_chunk(&pdta);

	ss_riff_close_chunk(&phdr_c);
	ss_riff_close_chunk(&pbag_c);
	ss_riff_close_chunk(&pmod_c);
	ss_riff_close_chunk(&pgen_c);
	ss_riff_close_chunk(&inst_c);
	ss_riff_close_chunk(&ibag_c);
	ss_riff_close_chunk(&imod_c);
	ss_riff_close_chunk(&igen_c);
	ss_riff_close_chunk(&shdr_c);

	ss_riff_close_chunk(&xphdr_c);
	ss_riff_close_chunk(&xpbag_c);
	ss_riff_close_chunk(&xpmod_c);
	ss_riff_close_chunk(&xpgen_c);
	ss_riff_close_chunk(&xinst_c);
	ss_riff_close_chunk(&xibag_c);
	ss_riff_close_chunk(&ximod_c);
	ss_riff_close_chunk(&xigen_c);
	ss_riff_close_chunk(&xshdr_c);

	return bank;

fail_bags:
	free(pbags);
	free(ibags);
fail_mods:
	free(pgens);
	free(igens);
	free(pmods);
	free(imods);
fail:
	ss_riff_close_chunk(&riff);
	ss_riff_close_chunk(&info_chunk);
	ss_riff_close_chunk(&xdta);
	ss_riff_close_chunk(&isfe);
	ss_riff_close_chunk(&curv_c);
	ss_riff_close_chunk(&xmod_c);
	ss_riff_close_chunk(&dmod_c);
	ss_riff_close_chunk(&sdta);
	ss_riff_close_chunk(&pdta);

	ss_riff_close_chunk(&phdr_c);
	ss_riff_close_chunk(&pbag_c);
	ss_riff_close_chunk(&pmod_c);
	ss_riff_close_chunk(&pgen_c);
	ss_riff_close_chunk(&inst_c);
	ss_riff_close_chunk(&ibag_c);
	ss_riff_close_chunk(&imod_c);
	ss_riff_close_chunk(&igen_c);
	ss_riff_close_chunk(&shdr_c);

	ss_riff_close_chunk(&xphdr_c);
	ss_riff_close_chunk(&xpbag_c);
	ss_riff_close_chunk(&xpmod_c);
	ss_riff_close_chunk(&xpgen_c);
	ss_riff_close_chunk(&xinst_c);
	ss_riff_close_chunk(&xibag_c);
	ss_riff_close_chunk(&ximod_c);
	ss_riff_close_chunk(&xigen_c);
	ss_riff_close_chunk(&xshdr_c);

	ss_file_close(smpl_data);
	ss_file_close(sm24_data);

	ss_soundbank_free(bank);
	return NULL;
}
