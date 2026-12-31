#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#if __has_include(<spessasynth_core/spessasynth.h>)
#include <spessasynth_core/indexed_byte_array.h>
#include <spessasynth_core/midi_enums.h>
#include <spessasynth_core/soundbank.h>
#else
#include "spessasynth/midi/midi_enums.h"
#include "spessasynth/soundbank/soundbank.h"
#include "spessasynth/utils/indexed_byte_array.h"
#endif
#include "modulator_curve.h"

/* ── Generator limits table ──────────────────────────────────────────────── */

const SS_GeneratorLimit SS_GENERATOR_LIMITS[SS_GEN_COUNT] = {
	/* 0  startAddrsOffset           */ { -32768, 32767, 0, 1 },
	/* 1  endAddrOffset              */ { -32768, 32767, 0, 1 },
	/* 2  startloopAddrsOffset       */ { -32768, 32767, 0, 1 },
	/* 3  endloopAddrsOffset         */ { -32768, 32767, 0, 1 },
	/* 4  startAddrsCoarseOffset     */ { -32768, 32767, 0, 1 },
	/* 5  modLfoToPitch              */ { -12000, 12000, 0, 2 },
	/* 6  vibLfoToPitch              */ { -12000, 12000, 0, 2 },
	/* 7  modEnvToPitch              */ { -12000, 12000, 0, 2 },
	/* 8  initialFilterFc            */ { 1500, 13500, 13500, 2 },
	/* 9  initialFilterQ             */ { 0, 960, 0, 1 },
	/* 10 modLfoToFilterFc           */ { -12000, 12000, 0, 2 },
	/* 11 modEnvToFilterFc           */ { -12000, 12000, 0, 2 },
	/* 12 endAddrsCoarseOffset       */ { -32768, 32767, 0, 1 },
	/* 13 modLfoToVolume             */ { -960, 960, 0, 1 },
	/* 14 unused1                    */ { 0, 0, 0, 0 },
	/* 15 chorusEffectsSend          */ { 0, 1000, 0, 1 },
	/* 16 reverbEffectsSend          */ { 0, 1000, 0, 1 },
	/* 17 pan                        */ { -500, 500, 0, 1 },
	/* 18 unused2                    */ { 0, 0, 0, 0 },
	/* 19 unused3                    */ { 0, 0, 0, 0 },
	/* 20 unused4                    */ { 0, 0, 0, 0 },
	/* 21 delayModLFO                */ { -32768, 5000, -12000, 2 },
	/* 22 freqModLFO                 */ { -16000, 4500, 0, 4 },
	/* 23 delayVibLFO                */ { -32768, 5000, -12000, 2 },
	/* 24 freqVibLFO                 */ { -16000, 4500, 0, 4 },
	/* 25 delayModEnv                */ { -32768, 5000, -12000, 2 },
	/* 26 attackModEnv               */ { -32768, 8000, -12000, 2 },
	/* 27 holdModEnv                 */ { -32768, 5000, -12000, 2 },
	/* 28 decayModEnv                */ { -12000, 8000, -12000, 2 },
	/* 29 sustainModEnv              */ { 0, 1000, 0, 1 },
	/* 30 releaseModEnv              */ { -12000, 8000, -12000, 2 },
	/* 31 keyNumToModEnvHold         */ { -1200, 1200, 0, 1 },
	/* 32 keyNumToModEnvDecay        */ { -1200, 1200, 0, 1 },
	/* 33 delayVolEnv                */ { -32768, 5000, -12000, 2 },
	/* 34 attackVolEnv               */ { -32768, 8000, -12000, 2 },
	/* 35 holdVolEnv                 */ { -32768, 5000, -12000, 2 },
	/* 36 decayVolEnv                */ { -12000, 8000, -12000, 2 },
	/* 37 sustainVolEnv              */ { 0, 1440, 0, 1 },
	/* 38 releaseVolEnv              */ { -12000, 8000, -12000, 2 },
	/* 39 keyNumToVolEnvHold         */ { -1200, 1200, 0, 1 },
	/* 40 keyNumToVolEnvDecay        */ { -1200, 1200, 0, 1 },
	/* 41 instrument                 */ { 0, 32767, 0, 0 },
	/* 42 reserved1                  */ { 0, 0, 0, 0 },
	/* 43 keyRange                   */ { 0, 127, 0, 0 },
	/* 44 velRange                   */ { 0, 127, 0, 0 },
	/* 45 startloopAddrsCoarseOffset */ { -32768, 32767, 0, 1 },
	/* 46 keyNum                     */ { -1, 127, -1, 1 },
	/* 47 velocity                   */ { -1, 127, -1, 1 },
	/* 48 initialAttenuation         */ { 0, 1440, 0, 1 },
	/* 49 reserved2                  */ { 0, 0, 0, 0 },
	/* 50 endloopAddrsCoarseOffset   */ { -32768, 32767, 0, 1 },
	/* 51 coarseTune                 */ { -120, 120, 0, 1 },
	/* 52 fineTune                   */ { -12700, 12700, 0, 1 },
	/* 53 sampleID                   */ { 0, 32767, 0, 0 },
	/* 54 sampleModes                */ { 0, 4, 0, 0 },
	/* 55 reserved3                  */ { 0, 0, 0, 0 },
	/* 56 scaleTuning                */ { 0, 1200, 100, 1 },
	/* 57 exclusiveClass             */ { 0, 32767, 0, 0 },
	/* 58 overridingRootKey          */ { -1, 127, -1, 0 },
	/* 59 unused5                    */ { 0, 0, 0, 0 },
	/* 60 endOper                    */ { 0, 0, 0, 0 },
	/* 61 filterType               */ { 0, 4, 0, 0 },
	/* 62 maxFilterFc              */ { 1500, 13500, 13500, 2 },
	/* 63 filterQOffset            */ { -960, 960, 0, 1 },
	/* 64 vibLfoToFilterFc         */ { -12000, 12000, 0, 2 },
	/* 65 vibLfoToVolume           */ { -960, 960, 0, 1 },
	/* 66 modLfoToAmplitude        */ { -1000, 1000, 0, 1 },
	/* SFe generators (67 onward match upstream) */
	/* 67 vibLfoToAmplitude        */ { -1000, 1000, 0, 1 },
	/* 68 fadeModLFO               */ { -32768, 5000, -32768, 2 },
	/* 69 fadeVibLFO               */ { -32768, 5000, -32768, 2 },
	/* 70 modLfoWaveform           */ { 0, 3, 0, 0 },
	/* 71 vibLfoWaveform           */ { 0, 3, 0, 0 },
	/* 72 modLfoStartPhase         */ { 0, 360, 0, 1 },
	/* 73 vibLfoStartPhase         */ { 0, 360, 0, 1 },
	/* 74 modEnv2ToPitch           */ { -12000, 12000, 0, 2 },
	/* 75 modEnv2ToFilterFc        */ { -12000, 12000, 0, 2 },
	/* 76 delayModEnv2             */ { -32768, 5000, -32768, 2 },
	/* 77 attackModEnv2            */ { -32768, 8000, -32768, 2 },
	/* 78 holdModEnv2              */ { -32768, 5000, -32768, 2 },
	/* 79 decayModEnv2             */ { -12000, 8000, -12000, 2 },
	/* 80 sustainModEnv2           */ { 0, 1000, 0, 1 },
	/* 81 releaseModEnv2           */ { -12000, 8000, -12000, 2 },
	/* 82 keyNumToModEnv2Hold      */ { -1200, 1200, 0, 1 },
	/* 83 keyNumToModEnv2Decay     */ { -1200, 1200, 0, 1 },
	/* 84 decay2VolEnv             */ { -12000, 8000, -12000, 2 },
	/* 85 sustain2VolEnv           */ { -1440, 1440, 0, 1 },
	/* 86 gain                     */ { -1440, 1440, 0, 1 },
	/* 87 delayVoice               */ { -32768, 5000, -32768, 2 },
	/* 88 ignoreNoteOff            */ { 0, 1, 0, 0 },
	/* 89 variationEffectsSend     */ { 0, 1000, 0, 1 },
	/* 90 instrumentMSB (SFe-only; full 0..65535 needs wider storage) */ { 0, 32767, 0, 0 },
	/* 91 sampleIDMSB (SFe-only)   */ { 0, 32767, 0, 0 },
};

int16_t ss_generator_clamp(SS_GeneratorType type, int16_t value) {
	if(type < 0 || type >= SS_GEN_COUNT) return 0;
	const SS_GeneratorLimit *lim = &SS_GENERATOR_LIMITS[type];
	if(value < lim->min) return lim->min;
	if(value > lim->max) return lim->max;
	return value;
}

int16_t ss_generator_add_and_clamp(SS_GeneratorType type,
                                   int16_t preset_value,
                                   int16_t instrument_value) {
	if(type < 0 || type >= SS_GEN_COUNT) return 0;
	const SS_GeneratorLimit *lim = &SS_GENERATOR_LIMITS[type];
	int32_t sum = (int32_t)preset_value + (int32_t)instrument_value;
	if(sum < lim->min) sum = lim->min;
	if(sum > lim->max) sum = lim->max;
	return (int16_t)sum;
}

/* ── Modulator ───────────────────────────────────────────────────────────── */

SS_Modulator ss_modulator_copy(const SS_Modulator *src) {
	SS_Modulator dst;
	memcpy(&dst, src, sizeof(SS_Modulator));
	dst.current_value = 0;
	return dst;
}

/* ── Default SF2 modulators (SF2 spec table 8.4.2) ──────────────────────── */

/*
 * Build source enum values:
 * Bits 15-10: curve type
 * Bit 9: is bipolar
 * Bit 8: is negative
 * Bit 7: is CC
 * Bits 6-0: source index
 *
 * Curve types: 0=linear, 1=concave, 2=convex, 3=switch
 * All values follow the SF2 spec exactly.
 */

#define DEFAULT_ATTENUATION_MOD_AMOUNT 960
#define DEFAULT_ATTENUATION_MOD_CURVE_TYPE SS_MODCURVE_CONCAVE

/* SFe custom curves for the envelope-time controllers (CC 72/73/75). The x
 * values are the center-max source values of the CC numbers; generated from
 * upstream's ATTACK_TIME_CURVE / DECAY_RELEASE_TIME_CURVE point tables. */
static const SS_CurvePoint ATTACK_TIME_POINTS[] = {
	{ 0, 0 }, { 8192, 8192 }, { 8842, 8192 }, { 8972, 8260 }, { 9232, 8453 },
	{ 9492, 8661 }, { 9882, 8988 }, { 10403, 9444 }, { 11183, 10149 },
	{ 12223, 11112 }, { 13523, 12337 }, { 15344, 14075 }, { 16384, 15074 },
};
static const SS_CurvePoint DECAY_RELEASE_POINTS[] = {
	{ 0, 0 }, { 6528, 7117 }, { 7424, 7758 }, { 8192, 8192 }, { 8322, 8265 },
	{ 8452, 8356 }, { 8712, 8539 }, { 8972, 8724 }, { 9232, 8912 },
	{ 9492, 9103 }, { 9752, 9295 }, { 10012, 9491 }, { 10273, 9688 },
	{ 10533, 9889 }, { 10793, 10091 }, { 11053, 10296 }, { 11313, 10503 },
	{ 11573, 10713 }, { 11833, 10925 }, { 12093, 11140 }, { 12353, 11357 },
	{ 12613, 11577 }, { 12873, 11799 }, { 13133, 12024 }, { 13393, 12251 },
	{ 13653, 12482 }, { 13913, 12715 }, { 14173, 12950 }, { 14434, 13189 },
	{ 14694, 13431 }, { 14954, 13675 }, { 15214, 13922 }, { 15474, 14172 },
	{ 15734, 14426 }, { 15994, 14682 }, { 16254, 14941 }, { 16384, 15074 },
};
static const SS_CustomCurve ATTACK_TIME_CURVE = {
	ATTACK_TIME_POINTS, sizeof(ATTACK_TIME_POINTS) / sizeof(ATTACK_TIME_POINTS[0])
};
static const SS_CustomCurve DECAY_RELEASE_TIME_CURVE = {
	DECAY_RELEASE_POINTS, sizeof(DECAY_RELEASE_POINTS) / sizeof(DECAY_RELEASE_POINTS[0])
};

/* Envelope-time modulator: bipolar CC through a custom curve, amount 9600. */
#define ENV_MOD(cc, dest, curve) \
	{ MODSRC(SS_MODCURVE_CUSTOM, true, false, true, (cc)), 0x0, (dest), 9600, 0, \
	  0, false, false, false, (curve), NULL }

const SS_Modulator SS_DEFAULT_MODULATORS[] = {
	/* ── SoundFont 2 default modulators ── */
	/* Velocity -> Attenuation */
	MODULATOR(
	MODSRC(DEFAULT_ATTENUATION_MOD_CURVE_TYPE, false, true, false, SS_MODSRC_NOTE_ON_VELOCITY),
	0x0, SS_GEN_INITIAL_ATTENUATION, DEFAULT_ATTENUATION_MOD_AMOUNT, 0),

	/* Mod Wheel -> Vibrato, scaled by the RPN 5 modulation depth range. */
	MODULATOR(0x0081, 0x0011, SS_GEN_VIB_LFO_TO_PITCH, 1600, 0),

	/* Volume -> Attenuation */
	MODULATOR(
	MODSRC(DEFAULT_ATTENUATION_MOD_CURVE_TYPE, false, true, true, SS_MIDCON_MAIN_VOLUME),
	0x0, SS_GEN_INITIAL_ATTENUATION, DEFAULT_ATTENUATION_MOD_AMOUNT, 0),

	/* Pitch wheel -> Tuning */
	MODULATOR(0x020e, 0x0010, SS_GEN_FINE_TUNE, 12700, 0),

	/* Pan -> Pan (amount 500, see SpessaSynth#59) */
	MODULATOR(0x028a, 0x0, SS_GEN_PAN, 500, 0),

	/* Expression -> Attenuation */
	MODULATOR(
	MODSRC(DEFAULT_ATTENUATION_MOD_CURVE_TYPE, false, true, true, SS_MIDCON_EXPRESSION),
	0x0, SS_GEN_INITIAL_ATTENUATION, DEFAULT_ATTENUATION_MOD_AMOUNT, 0),

	/* Reverb / chorus sends: the bank model uses the full 0-1000 range. */
	MODULATOR(0x00db, 0x0, SS_GEN_REVERB_EFFECTS_SEND, 1000, 0),
	MODULATOR(0x00dd, 0x0, SS_GEN_CHORUS_EFFECTS_SEND, 1000, 0),

	/* ── SpessaSynth default modulators ── */
	/* Envelope times (CC 73 attack, 75 decay, 72 release) via custom curves. */
	ENV_MOD(SS_MIDCON_ATTACK_TIME, SS_GEN_ATTACK_VOL_ENV, &ATTACK_TIME_CURVE),
	ENV_MOD(SS_MIDCON_DECAY_TIME, SS_GEN_DECAY_VOL_ENV, &DECAY_RELEASE_TIME_CURVE),
	ENV_MOD(SS_MIDCON_RELEASE_TIME, SS_GEN_RELEASE_VOL_ENV, &DECAY_RELEASE_TIME_CURVE),

	/* CC 74 brightness -> filter cutoff */
	MODULATOR(
	MODSRC(SS_MODCURVE_LINEAR, true, false, true, SS_MIDCON_BRIGHTNESS),
	0x0, SS_GEN_INITIAL_FILTER_FC, 4800, 0),

	/* CC 71 resonance -> filterQOffset (changes Q, not the level); only the
	 * half past the center raises it (switch amount source). */
	{ DEFAULT_RESONANT_MOD_SOURCE, DEFAULT_RESONANT_MOD_AMOUNT_SOURCE,
	  SS_GEN_FILTER_Q_OFFSET, 250, 0, 0, false, false, false, NULL, NULL },

	/* CC 67 soft pedal darkens the tone only. */
	MODULATOR(
	MODSRC(SS_MODCURVE_SWITCH, false, false, true, SS_MIDCON_SOFT_PEDAL),
	0x0, SS_GEN_INITIAL_FILTER_FC, -1200, 0),

	/* CC 94 variation depth -> variation (GS delay / XG variation) send. */
	MODULATOR(0x00de, 0x0, SS_GEN_VARIATION_EFFECTS_SEND, 1000, 0)
};

const size_t SS_DEFAULT_MODULATOR_COUNT =
sizeof(SS_DEFAULT_MODULATORS) / sizeof(SS_DEFAULT_MODULATORS[0]);

/* ── Zone ────────────────────────────────────────────────────────────────── */

void ss_zone_free(SS_Zone *z) {
	free(z->generators);
	free(z->modulators);
	z->generators = NULL;
	z->modulators = NULL;
	z->gen_count = 0;
	z->mod_count = 0;
}

/* ── Sample ──────────────────────────────────────────────────────────────── */

/* Forward declarations for the format-specific loaders */
bool ss_vorbis_decode(SS_BasicSample *s);
bool ss_flac_decode(SS_BasicSample *s);

bool ss_sample_decode(SS_BasicSample *s) {
	ss_mutex_enter(s->mutex);
	if(s->audio_data) {
		ss_mutex_leave(s->mutex);
		return true; /* already decoded */
	}

	if(s->audio_file) {
		/* Load the sample from a file object */
		switch(s->audio_file_type) {
			case SS_SMPLT_8BIT: {
				const size_t block_align = s->audio_file_block_align;
				const size_t frame_count = ss_file_size(s->audio_file) / block_align;
				uint8_t *temp = (uint8_t *)malloc(frame_count * block_align);
				s->audio_data = (float *)malloc((frame_count + SS_SAMPLE_COUNT_BUMP) * sizeof(float));
				if(temp && s->audio_data) {
					const uint8_t *in = temp;
					float *out = s->audio_data;
					ss_file_read_bytes(s->audio_file, 0, temp, frame_count * block_align);
					for(size_t i = 0; i < frame_count; i++)
						out[i] = ((float)in[i * block_align] - 128.0f) / 128.0f;
					memset(s->audio_data + frame_count, 0, SS_SAMPLE_COUNT_BUMP * sizeof(float));
					s->audio_data_length = frame_count;
				}
				free(temp);
				ss_mutex_leave(s->mutex);
				return true;
			}

			case SS_SMPLT_16BIT: {
				const size_t block_align = s->audio_file_block_align;
				const size_t frame_count = ss_file_size(s->audio_file) / block_align;
				uint8_t *temp = (uint8_t *)malloc(frame_count * block_align);
				s->audio_data = (float *)malloc((frame_count + SS_SAMPLE_COUNT_BUMP) * sizeof(float));
				if(temp && s->audio_data) {
					const uint8_t *in = temp;
					float *out = s->audio_data;
					ss_file_read_bytes(s->audio_file, 0, temp, frame_count * block_align);
					for(size_t i = 0; i < frame_count; i++) {
						int16_t sample = (int16_t)((uint16_t)in[i * block_align] | ((uint16_t)in[i * block_align + 1] << 8));
						out[i] = ((float)sample) / 32768.0f;
					}
					memset(s->audio_data + frame_count, 0, SS_SAMPLE_COUNT_BUMP * sizeof(float));
					s->audio_data_length = frame_count;
				}
				free(temp);
				ss_mutex_leave(s->mutex);
				return true;
			}

			case SS_SMPLT_SPLIT_24BIT: {
				if(!s->audio_file_sm24) {
					ss_mutex_leave(s->mutex);
					return false;
				}
				const size_t frame_count = ss_file_size(s->audio_file) / 2;
				if(ss_file_size(s->audio_file_sm24) != frame_count) {
					ss_mutex_leave(s->mutex);
					return false;
				}
				uint8_t *temp16 = (uint8_t *)malloc(frame_count * 2);
				uint8_t *temp8 = (uint8_t *)malloc(frame_count);
				s->audio_data = (float *)malloc((frame_count + SS_SAMPLE_COUNT_BUMP) * sizeof(float));
				if(temp16 && temp8 && s->audio_data) {
					const uint8_t *in16 = temp16;
					const uint8_t *in8 = temp8;
					float *out = s->audio_data;
					ss_file_read_bytes(s->audio_file, 0, temp16, frame_count * 2);
					ss_file_read_bytes(s->audio_file, 0, temp8, frame_count);
					for(size_t i = 0; i < frame_count; i++) {
						int32_t sample = (int32_t)(((uint32_t)in16[i * 2] << 16) | ((uint32_t)in16[i * 2 + 1] << 24) | ((uint32_t)in8[i] << 8)); 
						sample >>= 8;
						out[i] = (float)sample / 8388608.0f;
					}
					memset(s->audio_data + frame_count, 0, SS_SAMPLE_COUNT_BUMP * sizeof(float));
					s->audio_data_length = frame_count;
				}
				free(temp8);
				free(temp16);
				ss_mutex_leave(s->mutex);
				return true;
			}

			case SS_SMPLT_ALAW: {
				const size_t block_align = s->audio_file_block_align;
				const size_t frame_count = ss_file_size(s->audio_file) / block_align;
				uint8_t *temp = (uint8_t *)malloc(frame_count * block_align);
				s->audio_data = (float *)malloc((frame_count + SS_SAMPLE_COUNT_BUMP) * sizeof(float));
				if(temp && s->audio_data) {
					const uint8_t *in = temp;
					float *out = s->audio_data;
					ss_file_read_bytes(s->audio_file, 0, temp, frame_count * block_align);
					for(size_t i = 0; i < frame_count; i++) {
						const uint8_t input = (int)in[i * block_align];

						/* https://en.wikipedia.org/wiki/G.711#A-law */
						/* Re-toggle toggled bits */
						uint8_t sample = input ^ 0x55;

						/* Remove sign bit */
						sample &= 0x7f;

						/* Extract exponent */
						const uint8_t exponent = sample >> 4;
						/* Extract mantissa */
						int16_t mantissa = sample & 0xf;
						if(exponent > 0) {
							mantissa += 16; /* Add leading '1', if exponent > 0 */
						}

						mantissa = (mantissa << 4) + 0x8;
						if(exponent > 1) {
							mantissa = mantissa << (exponent - 1);
						}

						const int16_t s16sample = input > 127 ? mantissa : -mantissa;

						/* Convert to floating point */
						out[i] = (float)s16sample / 32768.0f;
					}
					memset(s->audio_data + frame_count, 0, SS_SAMPLE_COUNT_BUMP * sizeof(float));
					s->audio_data_length = frame_count;
				}
				free(temp);
				ss_mutex_leave(s->mutex);
				return true;
			}

			case SS_SMPLT_FLOAT: {
				const size_t block_align = s->audio_file_block_align;
				const size_t frame_count = ss_file_size(s->audio_file) / block_align;
				s->audio_data = (float *)malloc((frame_count + SS_SAMPLE_COUNT_BUMP) * sizeof(float));
				if(s->audio_data) {
					ss_file_read_bytes(s->audio_file, 0, (uint8_t *)s->audio_data, frame_count * sizeof(float));
					memset(s->audio_data + frame_count, 0, SS_SAMPLE_COUNT_BUMP * sizeof(float));
					s->audio_data_length = frame_count;
				}
				ss_mutex_leave(s->mutex);
				return true;
			}

			case SS_SMPLT_COMPRESSED: {
				size_t size = ss_file_size(s->audio_file);
				if(size >= 4) {
					uint8_t hdr[4];
					ss_file_read_bytes(s->audio_file, 0, hdr, 4);

					if(hdr[0] == 'O' && hdr[1] == 'g' && hdr[2] == 'g' && hdr[3] == 'S') {
#ifdef SS_HAVE_LIBVORBISFILE
						bool res = ss_vorbis_decode(s);
						ss_mutex_leave(s->mutex);
						return res;
#else
						ss_mutex_leave(s->mutex);
						return false;
#endif
					}
					if(hdr[0] == 'f' && hdr[1] == 'L' && hdr[2] == 'a' && hdr[3] == 'C') {
#ifdef SS_HAVE_LIBFLAC
						bool res = ss_flac_decode(s);
						ss_mutex_leave(s->mutex);
						return res;
#else
						return false;
#endif
					}
					break;
				}
			}
		}
	}

	if(s->is_compressed && s->compressed_data) {
		/* Dispatch to vorbis/FLAC/WAV decoder based on magic bytes */
		if(s->is_sf2pack) {
			s->audio_data = (float *)malloc(s->compressed_data_length + SS_SAMPLE_COUNT_BUMP * sizeof(float));
			if(s->audio_data) {
				memcpy(s->audio_data, s->compressed_data, s->compressed_data_length);
				s->audio_data_length = s->compressed_data_length / sizeof(float);
				memset(s->audio_data + s->audio_data_length, 0, SS_SAMPLE_COUNT_BUMP * sizeof(float));
				ss_mutex_leave(s->mutex);
				return true;
			}
			ss_mutex_leave(s->mutex);
			return false;
		}
		if(s->compressed_data_length >= 4) {
			const uint8_t *hdr = s->compressed_data;
			if(hdr[0] == 'O' && hdr[1] == 'g' && hdr[2] == 'g' && hdr[3] == 'S') {
#ifdef SS_HAVE_LIBVORBISFILE
				bool res = ss_vorbis_decode(s);
				ss_mutex_leave(s->mutex);
				return res;
#else
				ss_mutex_leave(s->mutex);
				return false;
#endif
			}
			if(hdr[0] == 'f' && hdr[1] == 'L' && hdr[2] == 'a' && hdr[3] == 'C') {
#ifdef SS_HAVE_LIBFLAC
				bool res = ss_flac_decode(s);
				ss_mutex_leave(s->mutex);
				return res;
#else
				ss_mutex_leave(s->mutex);
				return false;
#endif
			}
		}
		ss_mutex_leave(s->mutex);
		return false;
	}

	if(s->s16le_data && s->s16le_length >= 2) {
		size_t sample_count = s->s16le_length / 2;
		s->audio_data = (float *)malloc((sample_count + SS_SAMPLE_COUNT_BUMP) * sizeof(float)); /* Allocate a little more for interpolators */
		if(!s->audio_data) {
			ss_mutex_leave(s->mutex);
			return false;
		}
		memset(s->audio_data + sample_count, 0, SS_SAMPLE_COUNT_BUMP * sizeof(float));
		s->audio_data_length = sample_count;

		const int16_t *src = (const int16_t *)s->s16le_data;
		for(size_t i = 0; i < sample_count; i++) {
			s->audio_data[i] = (float)src[i] / 32768.0f;
		}
		ss_mutex_leave(s->mutex);
		return true;
	}

	if(s->u8_data && s->u8_length >= 1) {
		size_t sample_count = s->u8_length;
		s->audio_data = (float *)malloc((sample_count + SS_SAMPLE_COUNT_BUMP) * sizeof(float)); /* Allocate a little more for interpolators */
		if(!s->audio_data) {
			ss_mutex_leave(s->mutex);
			return false;
		}
		memset(s->audio_data + sample_count, 0, SS_SAMPLE_COUNT_BUMP * sizeof(float));
		s->audio_data_length = sample_count;

		const uint8_t *src = s->u8_data;
		for(size_t i = 0; i < sample_count; i++) {
			s->audio_data[i] = ((float)src[i] - 128.0f) / 128.0f;
		}
		ss_mutex_leave(s->mutex);
		return true;
	}

	/* Zero-length sample: create minimal silent buffer */
	s->audio_data = (float *)calloc(1 + SS_SAMPLE_COUNT_BUMP, sizeof(float));
	s->audio_data_length = 1;
	ss_mutex_leave(s->mutex);
	return true;
}

void ss_sample_free_data(SS_BasicSample *s) {
	/* audio_data is always owned by whichever struct decoded it. */
	free(s->audio_data);
	/* compressed_data / s16le_data / u8_data are owned only by bank samples. */
	if(s->owns_raw_data) {
		ss_mutex_free(s->mutex);
		ss_file_close(s->audio_file);
		free(s->compressed_data);
		free(s->s16le_data);
		free(s->u8_data);
	}
	s->mutex = NULL;
	s->audio_file = NULL;
	s->audio_data = NULL;
	s->compressed_data = NULL;
	s->s16le_data = NULL;
	s->u8_data = NULL;
	s->audio_data_length = 0;
}

/* ── Instrument ──────────────────────────────────────────────────────────── */

void ss_instrument_free(SS_BasicInstrument *inst) {
	ss_zone_free(&inst->global_zone);
	for(size_t i = 0; i < inst->zone_count; i++) {
		ss_zone_free(&inst->zones[i].base);
		if(inst->zones[i].sample) {
			ss_sample_free_data(inst->zones[i].sample);
			free(inst->zones[i].sample);
			inst->zones[i].sample = NULL;
		}
	}
	free(inst->zones);
	inst->zones = NULL;
	inst->zone_count = 0;
}

/* ── Preset ──────────────────────────────────────────────────────────────── */

void ss_preset_free(SS_BasicPreset *p) {
	ss_zone_free(&p->global_zone);
	for(size_t i = 0; i < p->zone_count; i++) {
		ss_zone_free(&p->zones[i].base);
	}
	free(p->zones);
	p->zones = NULL;
	p->zone_count = 0;
}

/* ── SynthesisData ───────────────────────────────────────────────────────── */

void ss_synthesis_data_free_array(SS_SynthesisData *data, size_t count) {
	if(!data) return;
	for(size_t i = 0; i < count; i++) {
		free(data[i].modulators);
	}
	free(data);
}

/* Two custom curves are identical only if their points match (upstream
 * CustomCurve.isIdentical); NULL (built-in curve) matches only NULL. */
static bool curves_identical(const SS_CustomCurve *a, const SS_CustomCurve *b) {
	if(a == b) return true;
	if(!a || !b) return false;
	if(a->count != b->count) return false;
	for(size_t i = 0; i < a->count; i++)
		if(a->points[i].x != b->points[i].x || a->points[i].y != b->points[i].y)
			return false;
	return true;
}

/* Returns true if two modulators are identical (same sources, dest, transform
 * type, and custom-curve points). Does not compare transform_amount — used for
 * SF2 spec §9.5 summing. Upstream ModulatorSource.isIdentical compares the
 * curve points, so modulators with different custom curves are not summed. */
bool ss_modulator_is_identical(const SS_Modulator *a, const SS_Modulator *b) {
	return a->source_enum == b->source_enum &&
	       a->amount_source_enum == b->amount_source_enum &&
	       a->dest_enum == b->dest_enum &&
	       a->transform_type == b->transform_type &&
	       curves_identical(a->primary_curve, b->primary_curve) &&
	       curves_identical(a->amount_curve, b->amount_curve);
}

/* Generators that are only valid at the instrument level: SF2 2.04 §8.1.2
 * says preset zones must ignore them, and upstream carries one
 * INSTRUMENT_ONLY_GENERATORS set used both for preset-zone generators and
 * for preset modulators targeting them (appliesToPreset). */
static bool generator_is_instrument_only(uint16_t type) {
	switch(type) {
		case SS_GEN_START_ADDRS_OFFSET: case SS_GEN_END_ADDR_OFFSET:
		case SS_GEN_STARTLOOP_ADDRS_OFFSET: case SS_GEN_ENDLOOP_ADDRS_OFFSET:
		case SS_GEN_START_ADDRS_COARSE_OFFSET: case SS_GEN_END_ADDRS_COARSE_OFFSET:
		case SS_GEN_STARTLOOP_ADDRS_COARSE_OFFSET: case SS_GEN_ENDLOOP_ADDRS_COARSE_OFFSET:
		case SS_GEN_KEYNUM: case SS_GEN_VELOCITY: case SS_GEN_SAMPLE_MODES:
		case SS_GEN_EXCLUSIVE_CLASS: case SS_GEN_OVERRIDING_ROOT_KEY:
		case SS_GEN_FILTER_TYPE: case SS_GEN_MOD_LFO_WAVEFORM:
		case SS_GEN_VIB_LFO_WAVEFORM: case SS_GEN_IGNORE_NOTE_OFF:
			return true;
		default:
			return false;
	}
}

/* Preset modulators that target an instrument-only generator are ignored,
 * so they supersede nothing (upstream appliesToPreset). */
static bool modulator_applies_to_preset(uint16_t dest) {
	return !generator_is_instrument_only(dest);
}

/* The generators whose values are a set of choices (upstream
 * ENUMERATED_GENERATORS): a stored value outside the defined ones, from a
 * later SFe version, counts as the default instead of the nearest one.
 * sampleModes is not here: the voice maps any value outside 0 to 4 to 0. */
static const SS_GeneratorType SS_ENUMERATED_GENERATORS[] = {
	SS_GEN_FILTER_TYPE, SS_GEN_MOD_LFO_WAVEFORM,
	SS_GEN_VIB_LFO_WAVEFORM, SS_GEN_IGNORE_NOTE_OFF
};

/* Of two identical modulators in a list the latter wins: drop every modulator
 * that has an identical later one (upstream Modulator.getLatestOnly). The copy
 * is shallow (curve pointers are shared), so compaction needs no freeing. */
static void modulator_latest_only(SS_Modulator *list, size_t *count) {
	size_t n = *count, out = 0;
	for(size_t i = 0; i < n; i++) {
		bool superseded = false;
		for(size_t j = i + 1; j < n; j++) {
			if(ss_modulator_is_identical(&list[i], &list[j])) {
				superseded = true;
				break;
			}
		}
		if(!superseded) list[out++] = list[i];
	}
	*count = out;
}

/*
 * Collect all synthesis data for a (note, velocity) pair.
 * Matches BasicPreset.getVoiceParameters() in basic_preset.ts:
 *  - Generators: defaults, overridden by inst global then inst zone, then preset
 *    generators are added (summed) with int16 clamp.  EMU attenuation applied here.
 *  - Modulators: inst zone + unique inst global + unique bank defaults + preset mods
 *    (identical preset+inst mods have their amounts summed per SF2 spec §9.5).
 */
size_t ss_preset_get_synthesis_data(const SS_BasicPreset *preset,
                                    int midi_note, int velocity,
                                    SS_SynthesisData **out_data) {
	size_t capacity = 32;
	SS_SynthesisData *result = (SS_SynthesisData *)calloc(capacity,
	                                                      sizeof(SS_SynthesisData));
	if(!result) {
		*out_data = NULL;
		return 0;
	}
	size_t count = 0;

	/* Bank default modulators (preset's parent bank, or global defaults).
	 * Of identical defaults only the last applies (upstream
	 * effectiveDefaultModulators caches Modulator.getLatestOnly); the stored
	 * list keeps its duplicates, so dedupe a shallow copy here. */
	const SS_Modulator *def_mods = SS_DEFAULT_MODULATORS;
	size_t def_mod_count = SS_DEFAULT_MODULATOR_COUNT;
	if(preset->parent_bank && preset->parent_bank->custom_default_modulators) {
		def_mods = preset->parent_bank->default_modulators;
		def_mod_count = preset->parent_bank->default_mod_count;
	}
	SS_Modulator *def_dedup = NULL;
	if(def_mod_count > 0) {
		def_dedup = (SS_Modulator *)malloc((def_mod_count + 1) * sizeof(SS_Modulator));
		if(def_dedup) {
			for(size_t m = 0; m < def_mod_count; m++) def_dedup[m] = def_mods[m];
			modulator_latest_only(def_dedup, &def_mod_count);
			def_mods = def_dedup;
		}
	}

	for(size_t pi = 0; pi < preset->zone_count; pi++) {
		const SS_PresetZone *pz = &preset->zones[pi];
		if(pz->base.key_range_min >= 0) {
			if(midi_note < pz->base.key_range_min ||
			   midi_note > pz->base.key_range_max) continue;
		}
		if(pz->base.vel_range_min >= 0) {
			if(velocity < pz->base.vel_range_min ||
			   velocity > pz->base.vel_range_max) continue;
		}

		SS_BasicInstrument *inst = pz->instrument;
		if(!inst) continue;

		/* Preset generator offsets: zero-based, type-indexed.
		 * Global zone sets first; local zone overrides (later write wins).
		 * Instrument-only generators are ignored at the preset level
		 * (upstream getVoiceParameters skips INSTRUMENT_ONLY_GENERATORS). */
		int16_t preset_gens[SS_GEN_COUNT];
		memset(preset_gens, 0, sizeof(preset_gens));
		for(size_t g = 0; g < preset->global_zone.gen_count; g++) {
			SS_GeneratorType t = preset->global_zone.generators[g].type;
			if(t >= 0 && t < SS_GEN_COUNT && !generator_is_instrument_only(t))
				preset_gens[t] = preset->global_zone.generators[g].value;
		}
		for(size_t g = 0; g < pz->base.gen_count; g++) {
			SS_GeneratorType t = pz->base.generators[g].type;
			if(t >= 0 && t < SS_GEN_COUNT && !generator_is_instrument_only(t))
				preset_gens[t] = pz->base.generators[g].value;
		}

		/* Preset modulator list: preset zone mods first, then unique from preset global. */
		size_t preset_mod_cap = pz->base.mod_count + preset->global_zone.mod_count;
		SS_Modulator *preset_mods = (SS_Modulator *)malloc(
		(preset_mod_cap + 1) * sizeof(SS_Modulator));
		size_t preset_mod_count = 0;
		if(preset_mods) {
			for(size_t m = 0; m < pz->base.mod_count; m++) {
				const SS_Modulator *pm = &pz->base.modulators[m];
				if(modulator_applies_to_preset(pm->dest_enum))
					preset_mods[preset_mod_count++] = ss_modulator_copy(pm);
			}
			modulator_latest_only(preset_mods, &preset_mod_count);
			/* Preset global: filter + keep-last, then add the unique ones. */
			SS_Modulator *gtmp = (SS_Modulator *)malloc(
				(preset->global_zone.mod_count + 1) * sizeof(SS_Modulator));
			if(gtmp) {
				size_t gcount = 0;
				for(size_t m = 0; m < preset->global_zone.mod_count; m++) {
					const SS_Modulator *gm = &preset->global_zone.modulators[m];
					if(modulator_applies_to_preset(gm->dest_enum))
						gtmp[gcount++] = ss_modulator_copy(gm);
				}
				modulator_latest_only(gtmp, &gcount);
				for(size_t m = 0; m < gcount; m++) {
					bool found = false;
					for(size_t k = 0; k < preset_mod_count; k++) {
						if(ss_modulator_is_identical(&preset_mods[k], &gtmp[m])) {
							found = true;
							break;
						}
					}
					if(!found)
						preset_mods[preset_mod_count++] = gtmp[m];
				}
				free(gtmp);
			}
		}

		for(size_t ii = 0; ii < inst->zone_count; ii++) {
			const SS_InstrumentZone *iz = &inst->zones[ii];
			if(iz->base.key_range_min >= 0) {
				if(midi_note < iz->base.key_range_min ||
				   midi_note > iz->base.key_range_max) continue;
			}
			if(iz->base.vel_range_min >= 0) {
				if(velocity < iz->base.vel_range_min ||
				   velocity > iz->base.vel_range_max) continue;
			}
			if(!iz->sample) continue;

			if(count >= capacity) {
				size_t old_capacity = capacity;
				capacity *= 2;
				SS_SynthesisData *tmp = (SS_SynthesisData *)realloc(
				result, capacity * sizeof(SS_SynthesisData));
				if(!tmp) {
					free(preset_mods);
					free(def_dedup);
					ss_synthesis_data_free_array(result, count);
					*out_data = NULL;
					return 0;
				}
				memset(tmp + old_capacity, 0, (capacity - old_capacity) * sizeof(SS_SynthesisData));
				result = tmp;
			}

			SS_SynthesisData *sd = &result[count++];
			memset(sd, 0, sizeof(*sd));
			sd->sample = iz->sample;

			/* Generator array: start with spec defaults, override with inst global,
			 * override with inst zone, then add (sum) preset generator offsets. */
			for(int g = 0; g < SS_GEN_COUNT; g++)
				sd->generators[g] = SS_GENERATOR_LIMITS[g].def;
			for(size_t g = 0; g < inst->global_zone.gen_count; g++) {
				SS_GeneratorType t = inst->global_zone.generators[g].type;
				if(t >= 0 && t < SS_GEN_COUNT)
					sd->generators[t] = inst->global_zone.generators[g].value;
			}
			for(size_t g = 0; g < iz->base.gen_count; g++) {
				SS_GeneratorType t = iz->base.generators[g].type;
				if(t >= 0 && t < SS_GEN_COUNT)
					sd->generators[t] = iz->base.generators[g].value;
			}
			/* Sum preset offsets — clamp to int16 range to prevent overflow
			 * (per-type range limits are applied later in the modulator compute). */
			for(int g = 0; g < SS_GEN_COUNT; g++) {
				int32_t sum = (int32_t)sd->generators[g] + (int32_t)preset_gens[g];
				if(sum > 32767) sum = 32767;
				if(sum < -32768) sum = -32768;
				sd->generators[g] = (int16_t)sum;
			}
			/* Enumerations out of their stored range fall back to the default,
			 * before any saturation the modulator compute applies. */
			for(size_t e = 0; e < sizeof(SS_ENUMERATED_GENERATORS) /
			                           sizeof(SS_ENUMERATED_GENERATORS[0]); e++) {
				SS_GeneratorType t = SS_ENUMERATED_GENERATORS[e];
				const SS_GeneratorLimit *lim = &SS_GENERATOR_LIMITS[t];
				if(sd->generators[t] < lim->min || sd->generators[t] > lim->max)
					sd->generators[t] = lim->def;
			}
			/* EMU initial attenuation correction: multiply by 0.4. All EMU sound
			 * cards have this quirk; all SF2 editors and players emulate it.
			 *
			 * Floored, not truncated, and in floating point -- upstream's
			 * Math.floor(gen * 0.4).  Integer division rounds toward zero, so
			 * a zone with negative attenuation (one that boosts) landed a
			 * centibel high: -46 gives -18 truncated where the floor is -19.
			 * The multiply is left as * 0.4 rather than * 4 / 10 because 0.4
			 * is not exact in binary, and the floor of a value that ought to
			 * be a whole number lands either side depending on the sign.
			 *
			 * SFe 4.0 banks already store true centibels (upstream applies the
			 * 0.4 factor in the SF2 reader, fromSF2Attenuation), so only SF2/SF3
			 * files need the correction here. */
			if(preset->parent_bank && preset->parent_bank->version.major < 4)
				sd->generators[SS_GEN_INITIAL_ATTENUATION] =
				(int16_t)lround((double)sd->generators[SS_GEN_INITIAL_ATTENUATION] * 0.4);

			/* Modulator list (SF2 spec §9.5):
			 *  1. Inst zone mods
			 *  2. Unique mods from inst global zone
			 *  3. Unique bank default mods
			 *  4. Preset mods: if an identical inst mod exists, sum amounts;
			 *     otherwise append. */
			size_t mod_cap = iz->base.mod_count + inst->global_zone.mod_count +
			                 def_mod_count + preset_mod_count;
			sd->modulators = (SS_Modulator *)malloc((mod_cap + 1) * sizeof(SS_Modulator));
			sd->mod_count = 0;
			if(sd->modulators) {
				/* 1. Inst zone mods (keep-last of identical) */
				for(size_t m = 0; m < iz->base.mod_count; m++)
					sd->modulators[sd->mod_count++] = ss_modulator_copy(&iz->base.modulators[m]);
				modulator_latest_only(sd->modulators, &sd->mod_count);
				/* 2. Unique from inst global zone (keep-last first) */
				SS_Modulator *igtmp = (SS_Modulator *)malloc(
					(inst->global_zone.mod_count + 1) * sizeof(SS_Modulator));
				if(igtmp) {
					size_t igcount = 0;
					for(size_t m = 0; m < inst->global_zone.mod_count; m++)
						igtmp[igcount++] = ss_modulator_copy(&inst->global_zone.modulators[m]);
					modulator_latest_only(igtmp, &igcount);
					for(size_t m = 0; m < igcount; m++) {
						bool found = false;
						for(size_t k = 0; k < sd->mod_count; k++) {
							if(ss_modulator_is_identical(&sd->modulators[k], &igtmp[m])) {
								found = true;
								break;
							}
						}
						if(!found)
							sd->modulators[sd->mod_count++] = igtmp[m];
					}
					free(igtmp);
				}
				/* 3. Unique bank defaults */
				for(size_t m = 0; m < def_mod_count; m++) {
					const SS_Modulator *dm = &def_mods[m];
					bool found = false;
					for(size_t k = 0; k < sd->mod_count; k++) {
						if(ss_modulator_is_identical(&sd->modulators[k], dm)) {
							found = true;
							break;
						}
					}
					if(!found)
						sd->modulators[sd->mod_count++] = ss_modulator_copy(dm);
				}
				/* 4. Preset mods: sum if identical, append if not */
				for(size_t m = 0; m < preset_mod_count; m++) {
					const SS_Modulator *pm = &preset_mods[m];
					size_t match = sd->mod_count;
					for(size_t k = 0; k < sd->mod_count; k++) {
						if(ss_modulator_is_identical(&sd->modulators[k], pm)) {
							match = k;
							break;
						}
					}
					if(match == sd->mod_count) {
						sd->modulators[sd->mod_count++] = ss_modulator_copy(pm);
					} else {
						sd->modulators[match].transform_amount += pm->transform_amount;
					}
				}
			}
		}

		free(preset_mods);
	}
	/* Array of struct copies only; curves are shared with the stored list. */
	free(def_dedup);

	*out_data = result;
	return count;
}

/* ── SoundBank ───────────────────────────────────────────────────────────── */

SS_SoundBank *ss_soundbank_new(void) {
	SS_SoundBank *bank = (SS_SoundBank *)calloc(1, sizeof(SS_SoundBank));
	if(bank) bank->gain = 1.0;
	return bank;
}

void ss_soundbank_free(SS_SoundBank *bank) {
	if(!bank) return;
	for(size_t i = 0; i < bank->preset_count; i++)
		ss_preset_free(&bank->presets[i]);
	free(bank->presets);
	for(size_t i = 0; i < bank->instrument_count; i++)
		ss_instrument_free(&bank->instruments[i]);
	free(bank->instruments);
	for(size_t i = 0; i < bank->sample_count; i++)
		ss_sample_free_data(&bank->samples[i]);
	free(bank->samples);
	if(bank->custom_default_modulators)
		free(bank->default_modulators);
	if(bank->custom_curves) {
		for(size_t i = 0; i < bank->custom_curve_count; i++)
			free((void *)bank->custom_curves[i].points);
		free(bank->custom_curves);
	}
	free(bank);
}

/* ── FilteredBank / FilteredBanks ────────────────────────────────────────── */

bool ss_filtered_bank_build_one(SS_FilteredBank *out,
                                SS_SoundBank *bank,
                                const SS_FilteredBankRule *rule) {
	if(!out || !bank || !rule) return false;

	const int src_prog = rule->source_program;
	const int src_bank = rule->source_bank;
	const int dst_prog = rule->destination_program;
	const int dst_bank = rule->destination_bank;
	const int dst_bank_msb = dst_bank & 0xff;
	const int dst_bank_lsb = (dst_bank >> 8) & 0xff;

	SS_BasicPreset *tmp = (SS_BasicPreset *)malloc(bank->preset_count * sizeof(SS_BasicPreset));
	if(!tmp && bank->preset_count > 0) return false;

	size_t kept = 0;
	for(size_t i = 0; i < bank->preset_count; i++) {
		const SS_BasicPreset *p = &bank->presets[i];
		if(src_prog >= 0 && p->program != src_prog) continue;
		if(src_bank >= 0) {
			int p_bank = p->bank_msb | (p->bank_lsb << 8) | (p->is_gm_gs_drum ? 128 : 0);
			if(p_bank != src_bank) continue;
		}

		SS_BasicPreset copy = *p; /* shallow copy; zones/global_zone pointers shared */
		copy.parent_bank = bank;

		if(src_prog >= 0) {
			copy.program = (uint8_t)(dst_prog & 0x7f);
		} else {
			copy.program = (uint8_t)((p->program + dst_prog) & 0x7f);
		}

		if(src_bank >= 0) {
			copy.bank_msb = (uint8_t)(dst_bank_msb & 0x7f);
			copy.bank_lsb = (uint8_t)(dst_bank_lsb & 0x7f);
		} else {
			copy.bank_msb = (uint8_t)((p->bank_msb + dst_bank_msb) & 0x7f);
			copy.bank_lsb = (uint8_t)((p->bank_lsb + dst_bank_lsb) & 0x7f);
		}

		tmp[kept++] = copy;
	}

	if(kept == 0) {
		free(tmp);
		out->parent_bank = bank;
		out->presets = NULL;
		out->preset_count = 0;
		out->minimum_channel = rule->minimum_channel;
		out->channel_count = rule->channel_count;
		return true;
	}

	/* Shrink to actual kept count; realloc failure is non-fatal (keep the
	 * larger buffer). */
	if(kept < bank->preset_count) {
		SS_BasicPreset *shrunk = (SS_BasicPreset *)realloc(tmp, kept * sizeof(SS_BasicPreset));
		if(shrunk) tmp = shrunk;
	}

	out->parent_bank = bank;
	out->presets = tmp;
	out->preset_count = kept;
	out->minimum_channel = rule->minimum_channel;
	out->channel_count = rule->channel_count;
	return true;
}

void ss_filtered_bank_dispose(SS_FilteredBank *fb) {
	if(!fb) return;
	free(fb->presets);
	fb->presets = NULL;
	fb->preset_count = 0;
	fb->parent_bank = NULL;
	fb->minimum_channel = 0;
	fb->channel_count = 0;
}

SS_FilteredBanks *ss_filtered_banks_build(SS_SoundBank *bank,
                                          const SS_FilteredBankRule *rules,
                                          size_t rule_count) {
	if(!bank) return NULL;

	SS_FilteredBankRule default_rule = { -1, -1, 0, 0, 0, 0 };
	const SS_FilteredBankRule *rule_ptr = rules;
	size_t actual_rule_count = rule_count;
	if(actual_rule_count == 0) {
		rule_ptr = &default_rule;
		actual_rule_count = 1;
	}

	SS_FilteredBanks *rval = (SS_FilteredBanks *)calloc(1, sizeof(*rval));
	if(!rval) return NULL;

	rval->fbanks = (SS_FilteredBank *)calloc(actual_rule_count, sizeof(*rval->fbanks));
	if(!rval->fbanks) {
		free(rval);
		return NULL;
	}
	rval->count = actual_rule_count;

	for(size_t i = 0; i < actual_rule_count; i++) {
		if(!ss_filtered_bank_build_one(&rval->fbanks[i], bank, &rule_ptr[i])) {
			for(size_t j = 0; j < i; j++) ss_filtered_bank_dispose(&rval->fbanks[j]);
			free(rval->fbanks);
			free(rval);
			return NULL;
		}
	}

	return rval;
}

void ss_filtered_banks_free(SS_FilteredBanks *fbs, bool free_banks) {
	if(!fbs) return;
	if(fbs->fbanks) {
		if(free_banks) {
			for(size_t i = 0; i < fbs->count; i++) {
				SS_SoundBank *parent = fbs->fbanks[i].parent_bank;
				if(!parent) continue;
				for(size_t j = i + 1; j < fbs->count; j++) {
					if(fbs->fbanks[j].parent_bank == parent)
						fbs->fbanks[j].parent_bank = NULL;
				}
				ss_soundbank_free(parent);
			}
		}
		for(size_t i = 0; i < fbs->count; i++) {
			free(fbs->fbanks[i].presets);
		}
		free(fbs->fbanks);
	}
	free(fbs);
}

typedef struct {
	SS_BasicPreset *preset;
	uint8_t bank_offset_msb;
	uint8_t bank_offset_lsb;
} SS_SoundBankMatch;

/* A selectable preset with its effective (offset-applied) bank, mirroring
 * upstream SoundBankManagerPreset. */
typedef struct {
	SS_BasicPreset *p;
	uint16_t msb;
	uint16_t lsb;
	uint32_t idx; /* insertion order, keeps the sort stable for dedup */
} SelectablePreset;

static bool selectable_is_drum(const SelectablePreset *e) {
	return e->p->is_gm_gs_drum ||
	       (e->p->parent_bank && e->p->parent_bank->is_xg_bank &&
	        ss_bank_msb_is_xg_drum(e->msb));
}
static bool selectable_is_xg_drum(const SelectablePreset *e) {
	return selectable_is_drum(e) && !e->p->is_gm_gs_drum;
}

/* Upstream MIDIPatchTools.compare: GM/GS drums last, then program, MSB, LSB. */
static int compare_selectable(const void *a, const void *b) {
	const SelectablePreset *aa = (const SelectablePreset *)a;
	const SelectablePreset *bb = (const SelectablePreset *)b;
	if(aa->p->is_gm_gs_drum && !bb->p->is_gm_gs_drum) return 1;
	if(!aa->p->is_gm_gs_drum && bb->p->is_gm_gs_drum) return -1;
	if(aa->p->program != bb->p->program) return (int)aa->p->program - (int)bb->p->program;
	if(aa->msb != bb->msb) return (int)aa->msb - (int)bb->msb;
	return (int)aa->lsb - (int)bb->lsb;
}

/* Deduplicate by patch identity (first bank wins), then sort by compare().
 * Mirrors SoundBankManager.generatePresetList. Returns the new count.
 *
 * Sorting by (compare_selectable key, insertion index) makes the dedup an
 * adjacency scan: within one identity run the smallest idx (the first bank)
 * comes first, so keeping the first of each run is exactly the old O(n^2)
 * first-wins behaviour. After dedup every identity key is unique, so
 * compare_selectable is a total order and the resulting permutation is
 * identical to dedup-then-qsort. */
static int compare_dedup_sort(const void *a, const void *b) {
	const SelectablePreset *aa = (const SelectablePreset *)a;
	const SelectablePreset *bb = (const SelectablePreset *)b;
	int c = compare_selectable(aa, bb);
	if(c != 0) return c;
	/* Equal compare_selectable key (which already implies equal
	 * is_gm_gs_drum): keep insertion order so the first bank leads its
	 * identity run. */
	return (int)aa->idx - (int)bb->idx; /* idx fits in int32 (preset counts do) */
}

static size_t selectable_dedup_sort(SelectablePreset *list, size_t count) {
	qsort(list, count, sizeof(*list), &compare_dedup_sort);
	size_t out = 0;
	for(size_t i = 0; i < count; i++) {
		if(out > 0 && list[out - 1].p->program == list[i].p->program &&
		   list[out - 1].msb == list[i].msb && list[out - 1].lsb == list[i].lsb &&
		   list[out - 1].p->is_gm_gs_drum == list[i].p->is_gm_gs_drum) {
			continue;
		}
		list[out++] = list[i];
	}
	return out;
}

/* Faithful port of upstream MIDIPatchTools.selectPatch over a sorted,
 * deduplicated selectable list. */
static SS_BasicPreset *select_patch_core(SelectablePreset *list, size_t count,
                                         uint8_t program, uint16_t bank_msb,
                                         uint16_t bank_lsb, int midi_system,
                                         bool is_drum_channel, bool channel10) {
	if(count == 0) return NULL;
	/* Upstream's BankSelectHacks.isSystemXG: GM2 selects presets by bank
	 * number exactly like XG does, only the drum/default banks differ. */
	const bool isXG = midi_system == SS_SYSTEM_XG || midi_system == SS_SYSTEM_GM2;
	const bool isGM2 = midi_system == SS_SYSTEM_GM2;
	if(is_drum_channel && isXG) {
		is_drum_channel = false;
		bank_lsb = 0;
		bank_msb = isGM2 ? 120 : 127;
	}
	const bool xgDrums = ss_bank_msb_is_xg_drum(bank_msb) && isXG;
	/* The part-10 SFX-kit (MSB 126) drum fallback is XG-only: GM2 part 10
	 * may turn melodic, so only the actual XG mode forces drums there. */
	const bool xgDrumFallback = xgDrums ||
	                            (channel10 && midi_system == SS_SYSTEM_XG &&
	                             bank_msb == 126);

	/* Exact match; melodic "MT" presets on bank 127 only count as XG drums
	 * when the preset declares itself a drum. */
	for(size_t i = 0; i < count; i++) {
		SelectablePreset *e = &list[i];
		if(e->p->program != program || e->msb != bank_msb || e->lsb != bank_lsb)
			continue;
		if(is_drum_channel || e->p->is_gm_gs_drum) {
			if(e->p->is_gm_gs_drum != is_drum_channel) continue;
		}
		if(!xgDrums || selectable_is_xg_drum(e)) return e->p;
		break;
	}

	if(is_drum_channel) {
		for(size_t i = 0; i < count; i++)
			if(list[i].p->is_gm_gs_drum && list[i].p->program == program &&
			   list[i].lsb == bank_lsb) return list[i].p;
		for(size_t i = 0; i < count; i++)
			if(list[i].p->is_gm_gs_drum && list[i].p->program == program)
				return list[i].p;
		for(size_t i = 0; i < count; i++)
			if(selectable_is_drum(&list[i]) && list[i].p->program == program &&
			   (program < 49 || list[i].msb == 120)) return list[i].p;
		for(size_t i = 0; i < count; i++)
			if(list[i].p->is_gm_gs_drum) return list[i].p;
		for(size_t i = 0; i < count; i++)
			if(selectable_is_drum(&list[i])) return list[i].p;
		return list[0].p;
	}

	if(xgDrumFallback) {
		for(size_t i = 0; i < count; i++)
			if(list[i].p->program == program && selectable_is_xg_drum(&list[i]))
				return list[i].p;
		for(size_t i = 0; i < count; i++) {
			if(selectable_is_drum(&list[i]) && list[i].p->program == program) {
				if(isGM2 || list[i].p->program < 49) return list[i].p;
				break;
			}
		}
		for(size_t i = 0; i < count; i++)
			if(selectable_is_xg_drum(&list[i])) return list[i].p;
		for(size_t i = 0; i < count; i++)
			if(selectable_is_drum(&list[i])) return list[i].p;
		return list[0].p;
	}

	/* Melodic preset: matching program, non-drum. */
	size_t mel_count = 0;
	for(size_t i = 0; i < count; i++)
		if(list[i].p->program == program && !selectable_is_drum(&list[i]))
			mel_count++;
	if(mel_count == 0) return list[0].p;
	SelectablePreset *mel = (SelectablePreset *)malloc(mel_count * sizeof(*mel));
	if(!mel) return list[0].p;
	size_t m = 0;
	for(size_t i = 0; i < count; i++)
		if(list[i].p->program == program && !selectable_is_drum(&list[i]))
			mel[m++] = list[i];
	SS_BasicPreset *result = NULL;
	if(!isXG) {
		for(size_t i = 0; i < mel_count && !result; i++)
			if(mel[i].msb == 0 && mel[i].lsb == bank_lsb) result = mel[i].p;
	}
	if(isXG && !result) {
		/* Upstream 5ed1a26: a missing XG variation falls back to the program's
		 * base voice, not to an unrelated voice carrying the same LSB on another
		 * bank.  Testcase: th06_08.mid (the Kr.Palto47 MU2000EX one). */
		/* SF2 stores one bank number, read as the MSB, so an XG variation may
		 * sit there.  A program with variations on MSB 0 stores them by the LSB,
		 * so its other MSBs are real banks; MSB 48, 64 and 126 are voice banks of
		 * their own (extra voices, SFX and SFX kits in MU2000EX). */
		bool sf2_variation = bank_msb == 0 &&
		                     bank_lsb != 48 && bank_lsb != 64 && bank_lsb != 126;
		if(sf2_variation) {
			for(size_t i = 0; i < mel_count; i++)
				if(mel[i].msb == 0 && mel[i].lsb != 0) { sf2_variation = false; break; }
		}
		/* BankSelectHacks.getDefaultBank: GM2 keeps its base voices on 121. */
		const uint16_t default_bank = isGM2 ? 121 : 0;
		if(sf2_variation) {
			for(size_t i = 0; i < mel_count && !result; i++)
				if(mel[i].msb == bank_lsb && mel[i].lsb == 0) result = mel[i].p;
		}
		if(!result && (bank_msb == 64 || bank_msb == 126)) {
			for(size_t i = 0; i < mel_count && !result; i++)
				if(mel[i].msb == bank_msb && mel[i].lsb == 0) result = mel[i].p;
		}
		if(!result) {
			for(size_t i = 0; i < mel_count && !result; i++)
				if(mel[i].msb == default_bank && mel[i].lsb == 0) result = mel[i].p;
		}
		if(!result) {
			for(size_t i = 0; i < mel_count && !result; i++)
				if(mel[i].msb == 0 && mel[i].lsb == 0) result = mel[i].p;
		}
	}
	if(!result) {
		for(size_t i = 0; i < mel_count && !result; i++)
			if(isXG ? mel[i].lsb == bank_lsb : mel[i].msb == bank_msb)
				result = mel[i].p;
	}
	if(!result && (bank_lsb != 64 || !isXG)) {
		const uint16_t bank = bank_msb > bank_lsb ? bank_msb : bank_lsb;
		for(size_t i = 0; i < mel_count && !result; i++)
			if(mel[i].lsb == bank || mel[i].msb == bank) result = mel[i].p;
	}
	if(!result) result = mel[0].p;
	free(mel);
	return result;
}SS_BasicPreset *ss_soundbanks_find_preset(SS_SoundBank **banks,
                                          const uint16_t *bank_offsets,
                                          size_t bank_count,
                                          uint8_t program,
                                          uint16_t bank_msb,
                                          uint16_t bank_lsb,
                                          int midi_system,
                                          bool is_drum_channel) {
	size_t cap = 0;
	for(size_t b = 0; b < bank_count; b++) cap += banks[b]->preset_count;
	if(cap == 0) return NULL;
	SelectablePreset *list = (SelectablePreset *)malloc(cap * sizeof(*list));
	if(!list) return NULL;
	size_t count = 0;
	for(size_t b = 0; b < bank_count; b++) {
		SS_SoundBank *bank = banks[b];
		const uint16_t off_msb = bank_offsets[b] & 0xff;
		const uint16_t off_lsb = bank_offsets[b] >> 8;
		for(size_t i = 0; i < bank->preset_count; i++) {
			SS_BasicPreset *p = &bank->presets[i];
			list[count].p = p;
			list[count].msb = (uint16_t)(p->bank_msb + off_msb);
			list[count].lsb = (uint16_t)(p->bank_lsb + off_lsb);
			list[count].idx = (uint32_t)count;
			count++;
		}
	}
	count = selectable_dedup_sort(list, count);
	SS_BasicPreset *r = select_patch_core(list, count, program, bank_msb, bank_lsb,
	                                      midi_system, is_drum_channel, false);
	free(list);
	return r;
}/**
 * Single bank helper for the above function.
 *
 * Capital tone fallback will fail seriously if using this to single
 * step multiple banks.
 */
SS_BasicPreset *ss_soundbank_find_preset(SS_SoundBank *bank,
                                         uint16_t bank_offset,
                                         uint8_t program,
                                         uint16_t bank_msb,
                                         uint16_t bank_lsb,
                                         int midi_system,
                                         bool is_drum_channel) {
	return ss_soundbanks_find_preset(&bank, &bank_offset, 1, program, bank_msb,
	                                 bank_lsb, midi_system, is_drum_channel);
}

/* Mirrors the 4-stage cascade in ss_soundbanks_find_preset above, but
 * iterates filtered banks (no runtime offset — offsets are baked into
 * the filtered preset copies) and honors per-fbank channel ranges. */
static inline bool fbank_channel_match(const SS_FilteredBank *fb, int target_channel) {
	if(target_channel < 0) return true;
	if(fb->channel_count <= 0) return true;
	return target_channel >= fb->minimum_channel &&
	       target_channel < fb->minimum_channel + fb->channel_count;
}

SS_BasicPreset *ss_filtered_banks_find_preset(SS_FilteredBank *const *fbanks,
                                              size_t fbank_count,
                                              int target_channel,
                                              uint8_t program,
                                              uint16_t bank_msb,
                                              uint16_t bank_lsb,
                                              int midi_system,
                                              bool is_drum_channel) {
	size_t cap = 0;
	for(size_t b = 0; b < fbank_count; b++)
		if(fbank_channel_match(fbanks[b], target_channel))
			cap += fbanks[b]->preset_count;
	if(cap == 0) return NULL;
	SelectablePreset *list = (SelectablePreset *)malloc(cap * sizeof(*list));
	if(!list) return NULL;
	size_t count = 0;
	for(size_t b = 0; b < fbank_count; b++) {
		SS_FilteredBank *fb = fbanks[b];
		if(!fbank_channel_match(fb, target_channel)) continue;
		for(size_t i = 0; i < fb->preset_count; i++) {
			SS_BasicPreset *p = &fb->presets[i];
			list[count].p = p;
			list[count].msb = p->bank_msb;
			list[count].lsb = p->bank_lsb;
			list[count].idx = (uint32_t)count;
			count++;
		}
	}
	count = selectable_dedup_sort(list, count);
	const bool channel10 = target_channel >= 0 && (target_channel % 16) == 9;
	SS_BasicPreset *r = select_patch_core(list, count, program, bank_msb, bank_lsb,
	                                      midi_system, is_drum_channel, channel10);
	free(list);
	return r;
}static int compare_presets(const void *a, const void *b) {
	SS_BasicPreset *aa = (SS_BasicPreset *)a;
	SS_BasicPreset *bb = (SS_BasicPreset *)b;

	/* Force drum presets to be last */
	bool a_is_drum = ss_preset_is_drum(aa);
	bool b_is_drum = ss_preset_is_drum(bb);
	if(a_is_drum && !b_is_drum)
		return 1;
	if(!a_is_drum && b_is_drum)
		return -1;

	/* First, sort by program */
	if(aa->program != bb->program)
		return (int)aa->program - (int)bb->program;

	/* Next, sort by bank MSB */
	if(aa->bank_msb != bb->bank_msb)
		return (int)aa->bank_msb - (int)bb->bank_msb;

	/* Finally, sort by bank LSB */
	return (int)aa->bank_lsb - (int)bb->bank_lsb;
}

static void soundbank_parse(SS_SoundBank *bank) {
	bank->is_xg_bank = false;
	// Definitions for XG:
	// At least one preset with bank 127, 126 or 120
	// MUST be a valid XG bank.
	// Allowed banks: (see XG specification)
	// Note: XG spec numbers the programs from 1...
	static const bool allowedPrograms[128] = {
		[0] = true, [1] = true, [2] = true, [3] = true, [4] = true, [5] = true, [6] = true, [7] = true, [8] = true, [9] = true, [16] = true, [17] = true, [24] = true, [25] = true, [26] = true, [27] = true, [28] = true, [29] = true, [30] = true, [31] = true, [32] = true, [33] = true, [40] = true, [41] = true, [48] = true, [56] = true, [57] = true, [58] = true, [64] = true, [65] = true, [66] = true, [126] = true, [127] = true
	};

	for(size_t i = 0; i < bank->preset_count; i++) {
		SS_BasicPreset *p = &bank->presets[i];
		if(ss_bank_msb_is_xg_drum(p->bank_msb)) {
			bank->is_xg_bank = true;
			if(p->program < 128 && !allowedPrograms[p->program]) {
				// Not valid!
				bank->is_xg_bank = false;
				break;
			}
		}
	}

	/* Sort the instruments by matching priority */
	qsort(bank->presets, bank->preset_count, sizeof(SS_BasicPreset), &compare_presets);
}

/* Forward declarations for the format-specific loaders */
SS_SoundBank *ss_soundfont_load(SS_File *file, bool riff64);
SS_SoundBank *ss_dls_load(SS_File *file, bool riff64);

extern void ss_unit_converter_init(void);

/* Entry point: dispatch to SF2/DLS reader */
SS_SoundBank *ss_soundbank_load(SS_File *file) {
	ss_unit_converter_init();

	if(!file) return NULL;
	size_t size = ss_file_size(file);
	if(size < 12) return NULL;
	/* SF2/SF3: "RIFF" or "RIFS" + size + "sfbk"/"sfpk"/"sfen" */
	SS_SoundBank *res = NULL;
	char riff_id[5];
	ss_file_read_string(file, 0, riff_id, 4);
	if(riff_id[0] == 'R' && riff_id[1] == 'I' && riff_id[2] == 'F' && (riff_id[3] == 'F' || riff_id[3] == 'S')) {
		const bool riff64 = riff_id[3] == 'S';
		const size_t size_size = riff64 ? 8 : 4;
		if(size >= (8 + size_size)) {
			char sig[5];
			ss_file_read_string(file, 4 + size_size, sig, 4);
			if((sig[0] == 's' && sig[1] == 'f' && sig[2] == 'b' && sig[3] == 'k') ||
			   (sig[0] == 's' && sig[1] == 'f' && sig[2] == 'p' && sig[3] == 'k') ||
			   (sig[0] == 's' && sig[1] == 'f' && sig[2] == 'e' && sig[3] == 'n')) {
				res = ss_soundfont_load(file, riff64);
			}
			/* DLS: "RIFF" + size + "DLS " */
			else if(sig[0] == 'D' && sig[1] == 'L' && sig[2] == 'S' && sig[3] == ' ') {
				res = ss_dls_load(file, riff64);
			}
		}
	}
	if(res) soundbank_parse(res);
	return res;
}

void ss_preset_precache(SS_BasicPreset *p) {
	if(!p) return;
	for(size_t z = 0; z < p->zone_count; z++) {
		SS_PresetZone *zone = &p->zones[z];
		SS_BasicInstrument *inst = zone->instrument;
		if(inst) {
			for(size_t iz = 0; iz < inst->zone_count; iz++) {
				SS_InstrumentZone *instzone = &inst->zones[iz];
				if(instzone->sample) {
					/* No failure checking, the bank will still be loaded. */
					ss_sample_decode(instzone->sample);
				}
			}
		}
	}
}

bool ss_preset_is_xg_drum(const SS_BasicPreset *p) {
	/* An XG drum preset is any drum preset that is not a GM/GS one. */
	return ss_preset_is_drum(p) && !p->is_gm_gs_drum;
}

bool ss_preset_is_drum(const SS_BasicPreset *p) {
	/* Bank MSB 120/127 only means drums when the parent bank is a valid XG
	 * bank.  Plenty of GS banks put melodic "MT" presets on bank 127, and
	 * treating those as drums makes a drum channel pick a piano.
	 * Testcase: 4gmgsmt-sf2_04-compat.sf2, TyrolandGS30 (bank 127 = CM-64). */
	return p->is_gm_gs_drum ||
	       (p->parent_bank && p->parent_bank->is_xg_bank &&
	        ss_bank_msb_is_xg_drum(p->bank_msb));
}
