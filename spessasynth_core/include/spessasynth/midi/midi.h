#ifndef SS_MIDI_H
#define SS_MIDI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if __has_include(<spessasynth_core/generator_types.h>)
#include <spessasynth_core/file.h>
#include <spessasynth_core/midi_enums.h>
#else
#include "spessasynth/midi/midi_enums.h"
#include "spessasynth/utils/file.h"
#endif

#if defined(_MSC_VER) && __has_include("spessasynth_exports.h")
#include "spessasynth_exports.h"
#elif !defined(SPESSASYNTH_EXPORTS)
#define SPESSASYNTH_EXPORTS
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* ── Loop points ─────────────────────────────────────────────────────────── */

typedef enum {
	SS_LOOP_TYPE_HARD = 0,
	SS_LOOP_TYPE_SOFT = 1
} SS_MIDILoopType;

typedef struct {
	size_t start;
	size_t end;
	SS_MIDILoopType type;
} SS_MIDILoop;

/* ── A single MIDI event ─────────────────────────────────────────────────── */

typedef struct {
	size_t ticks; /* absolute ticks from track start */
	uint8_t status_byte; /* for voice: 0x80-0xEF; for meta/sysex: type byte */
	uint16_t track_index; /* index into SS_MIDIFile.tracks — used for multi-port channel offset */
	uint8_t *data; /* owned; NULL for events with no data bytes */
	size_t data_length;
} SS_MIDIMessage;

/** Free the data buffer inside a message (does not free the struct itself). */
void SPESSASYNTH_EXPORTS ss_midi_message_free_data(SS_MIDIMessage *msg);

/* ── A single MIDI track ─────────────────────────────────────────────────── */

typedef struct {
	char name[256];
	int port; /* starting port (first MIDI Port event), -1 if not set;
	           * later port events switch it during playback */
	uint8_t channels_used; /* bitmask for channels 0-7; extended as needed */
	uint32_t channels_used_hi; /* channels 8-15 */
	SS_MIDIMessage *events;
	size_t event_count;
	size_t event_capacity;
	SS_MIDILoop loop;
} SS_MIDITrack;

SS_MIDITrack SPESSASYNTH_EXPORTS *ss_midi_track_new(void);
void SPESSASYNTH_EXPORTS ss_midi_track_clear(SS_MIDITrack *track);
bool SPESSASYNTH_EXPORTS ss_midi_track_push_event(SS_MIDITrack *track, SS_MIDIMessage msg);
void SPESSASYNTH_EXPORTS ss_midi_track_delete_event(SS_MIDITrack *track, size_t index);

/* ── Tempo change entry ───────────────────────────────────────────────────── */

typedef struct {
	size_t ticks;
	double tempo; /* BPM */
} SS_TempoChange;

/* ── RMID info fields ─────────────────────────────────────────────────────── */

typedef struct {
	uint8_t *name;
	size_t name_len;
	uint8_t *artist;
	size_t artist_len;
	uint8_t *album;
	size_t album_len;
	uint8_t *genre;
	size_t genre_len;
	uint8_t *picture;
	size_t picture_len; /* raw image bytes */
	uint8_t *comment;
	size_t comment_len;
	uint8_t *copyright;
	size_t copyright_len;
	uint8_t *creation_date;
	size_t creation_date_len;
	uint8_t *info_encoding;
	size_t info_encoding_len;
	/* Additional fields matching TypeScript rmidiInfo */
	uint8_t *engineer;
	size_t engineer_len;
	uint8_t *software;
	size_t software_len;
	uint8_t *subject;
	size_t subject_len;
	uint8_t *midi_encoding;
	size_t midi_encoding_len;
} SS_RMIDIInfo;

void SPESSASYNTH_EXPORTS ss_rmidi_info_free(SS_RMIDIInfo *info);

/* ── The MIDI file ────────────────────────────────────────────────────────── */

typedef struct {
	SS_MIDITrack *tracks;
	size_t track_count;
	size_t track_capacity;
	uint16_t time_division;
	uint8_t format; /* 0, 1, or 2 */
	double duration; /* seconds */
	size_t first_note_on; /* ticks */
	size_t last_voice_event_tick;
	SS_MIDILoop loop;
	struct {
		uint32_t min;
		uint32_t max;
	} key_range;

	SS_TempoChange *tempo_changes; /* sorted ascending by tick */
	size_t tempo_change_count;
	size_t tempo_change_capacity;

	int *port_channel_offset_map;
	size_t port_channel_offset_map_count;
	/* Ports that play notes: only these have channels. A voice message or
	 * part SysEx on any other port is dropped; global SysEx still applies.
	 * When no track with notes declares a port, every named port shares the
	 * first 16 channels and is marked here. */
	bool note_ports[SS_MIDI_PORT_COUNT];

	/* RMID fields */
	int bank_offset;
	bool is_dls_rmidi;
	bool is_karaoke;
	bool is_multi_port;
	SS_RMIDIInfo rmidi_info;

	/* Embedded sound bank (owned) */
	uint8_t *embedded_soundbank;
	size_t embedded_soundbank_size;

	/* Binary name (owned, raw bytes) */
	uint8_t *binary_name;
	size_t binary_name_length;

	char file_name[512];

	SS_MIDIMessage *timeline; /* All data unowned, free only the main pointer on close */
	size_t timeline_count;
} SS_MIDIFile;

SS_MIDIFile SPESSASYNTH_EXPORTS *ss_midi_new(void);
void SPESSASYNTH_EXPORTS ss_midi_free(SS_MIDIFile *midi);

/** Parse a MIDI/RMIDI/XMF file from a raw buffer. Returns NULL on error. */
SS_MIDIFile SPESSASYNTH_EXPORTS *ss_midi_load(SS_File *file, const char *file_name);

/** Serialize to Standard MIDI File format.  Caller must free() the buffer. */
bool SPESSASYNTH_EXPORTS ss_midi_write(const SS_MIDIFile *midi, SS_File *file);

/** Convert MIDI ticks to seconds using the embedded tempo map. */
double SPESSASYNTH_EXPORTS ss_midi_ticks_to_seconds(const SS_MIDIFile *midi, size_t ticks);

/** Convert seconds to absolute MIDI ticks using the embedded tempo map. */
size_t SPESSASYNTH_EXPORTS ss_seconds_to_midi_tick(const SS_MIDIFile *m, double seconds);

/** Rebuild internal caches (tempo map, loop, ports, name). Call after editing. */
void SPESSASYNTH_EXPORTS ss_midi_flush(SS_MIDIFile *midi);

/** Rebuild timeline. Called by the sequencer, or anything else that needs
 * the timeline track. Returns false on allocation error. */
bool SPESSASYNTH_EXPORTS ss_midi_ensure_timeline(SS_MIDIFile *midi);

/* ── EMIDI (Extended MIDI) classification and filtering ──────────────────── */

/**
 * EMIDI track-designation classification based on CC 110 values.
 *
 * SS_EMIDI_KIND_ANY   : the track has no CC 110 event; it is intended for
 *                      any receiver (the default, standard-MIDI behavior).
 * SS_EMIDI_KIND_GM    : at least one of the track's CC 110 designations
 *                      names General MIDI (0) or every card (127).  One
 *                      match is enough — a track designated for several
 *                      cards plays on each of them.
 * SS_EMIDI_KIND_OTHER : the track carries CC 110 designations and none of
 *                      them names us — it is the copy authored for some
 *                      other card (Sound Canvas, AWE32, Adlib, …).
 */
typedef enum {
	SS_EMIDI_KIND_ANY = 0,
	SS_EMIDI_KIND_GM = 1,
	SS_EMIDI_KIND_OTHER = 2
} SS_EMIDIKind;

/** Classify a single track by its EMIDI CC 110 designations. */
SS_EMIDIKind SPESSASYNTH_EXPORTS ss_midi_track_emidi_kind(const SS_MIDITrack *track);

/** Returns true when the file carries any of CC 112..119, the part of the
 *  block Apogee's Extended MIDI claims that no other convention uses.
 *
 *  CC 110 and CC 111 are deliberately not tested: LeapFrog writes CC 110
 *  as a loop begin and CC 111 as its end, and RPG Maker writes CC 111 as
 *  a loop start, so neither one on its own says anything.  The trade is
 *  that an EMIDI file using nothing but track designations answers false
 *  here and so goes unfiltered.
 *
 *  Useful to decide whether to run EMIDI filtering at all.  Note that
 *  filtering itself keys on CC 110 alone, so the two are independent: a
 *  file can answer false here and still have tracks that
 *  ss_midi_remove_emidi_non_gm would drop, and vice versa. */
bool SPESSASYNTH_EXPORTS ss_midi_has_emidi(const SS_MIDIFile *midi);

/** Drop tracks whose EMIDI CC 110 designations all name cards other than
 *  ours.  Tracks without CC 110, and tracks naming General MIDI (0) or
 *  every card (127) among their designations, are preserved.  After
 *  calling this you should invoke ss_midi_flush to refresh derived caches
 *  (duration, loop, etc.).
 *
 *  Returns the number of tracks removed. */
size_t SPESSASYNTH_EXPORTS ss_midi_remove_emidi_non_gm(SS_MIDIFile *midi);

/** Returns true if any track contains a GS SysEx reset */
bool SPESSASYNTH_EXPORTS ss_midi_has_gs(const SS_MIDIFile *midi);

/** Returns true if any track contains a General MIDI 2 SysEx reset */
bool SPESSASYNTH_EXPORTS ss_midi_has_gm2(const SS_MIDIFile *midi);

#ifdef __cplusplus
}
#endif

#endif /* SS_MIDI_H */
