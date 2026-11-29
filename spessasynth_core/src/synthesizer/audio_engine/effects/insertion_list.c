/**
 * insertion_list.c
 * Registry of the available insertion effects.
 *
 * Port of upstream effects/insertion_list.ts, which holds the equivalent
 * array of processor constructors.  Each entry lives in its own file under
 * gs/dsp/effects/.
 */

#include "gs/dsp/insertion_internal.h"

typedef struct {
	uint32_t type; /* MSB<<8 | LSB */
	SS_InsertionProcessor *(*create)(uint32_t type, uint32_t sample_rate,
	                                 uint32_t max_buf_size);
} SS_InsertionEntry;

static const SS_InsertionEntry INSERTION_EFFECT_LIST[] = {
	{ 0x0000, ss_insertion_thru_create },
	{ 0x0100, ss_insertion_stereo_eq_create },
	{ 0x0101, ss_insertion_spectrum_create },
	{ 0x0102, ss_insertion_enhancer_create },
	{ 0x0130, ss_insertion_compressor_create },
	{ 0x0131, ss_insertion_limiter_create },
	{ 0x0120, ss_insertion_phaser_create },
	{ 0x0121, ss_insertion_auto_wah_create },
	{ 0x0123, ss_insertion_stereo_flanger_create },
	{ 0x0124, ss_insertion_step_flanger_create },
	{ 0x0110, ss_insertion_overdrive_create },
	{ 0x0111, ss_insertion_distortion_create },
	{ 0x0125, ss_insertion_tremolo_create },
	{ 0x0126, ss_insertion_auto_pan_create },
	{ 0x0140, ss_insertion_hexa_chorus_create },
	{ 0x0141, ss_insertion_tremolo_chorus_create },
	{ 0x0142, ss_insertion_stereo_chorus_create },
	{ 0x0143, ss_insertion_space_d_create },
	{ 0x0150, ss_insertion_stereo_delay_create },
	{ 0x0151, ss_insertion_modulation_delay_create },
	{ 0x0152, ss_insertion_triple_tap_delay_create },
	{ 0x0153, ss_insertion_quad_tap_delay_create },
	{ 0x0154, ss_insertion_time_control_delay_create },
	{ 0x0144, ss_insertion_three_d_chorus_create },
	{ 0x0157, ss_insertion_three_d_delay_create },
	{ 0x0170, ss_insertion_three_d_auto_create },
	{ 0x0171, ss_insertion_three_d_manual_create },
	{ 0x0200, ss_insertion_overdrive_chorus_create },
	{ 0x0201, ss_insertion_overdrive_flanger_create },
	{ 0x0202, ss_insertion_overdrive_delay_create },
	{ 0x0203, ss_insertion_distortion_chorus_create },
	{ 0x0204, ss_insertion_distortion_flanger_create },
	{ 0x0205, ss_insertion_distortion_delay_create },
	{ 0x0206, ss_insertion_enhancer_chorus_create },
	{ 0x0207, ss_insertion_enhancer_flanger_create },
	{ 0x0208, ss_insertion_enhancer_delay_create },
	{ 0x0209, ss_insertion_chorus_delay_create },
	{ 0x020a, ss_insertion_flanger_delay_create },
	{ 0x020b, ss_insertion_chorus_flanger_create },
	{ 0x0122, ss_insertion_rotary_create },
	{ 0x1100, ss_insertion_modulation_parallel_create },
	{ 0x1101, ss_insertion_modulation_parallel_create },
	{ 0x1102, ss_insertion_modulation_parallel_create },
	{ 0x1103, ss_insertion_parallel_combination_create },
	{ 0x1104, ss_insertion_parallel_combination_create },
	{ 0x1105, ss_insertion_parallel_combination_create },
	{ 0x1106, ss_insertion_parallel_combination_create },
	{ 0x1107, ss_insertion_parallel_combination_create },
	{ 0x1108, ss_insertion_parallel_combination_create },
	{ 0x0172, ss_insertion_lo_fi_1_create },
	{ 0x0173, ss_insertion_lo_fi_2_create },
	{ 0x0155, ss_insertion_reverb_create },
	{ 0x0156, ss_insertion_gate_reverb_create },
	{ 0x0160, ss_insertion_two_voice_pitch_shifter_create },
	{ 0x0161, ss_insertion_feedback_pitch_shifter_create },
	{ 0x0103, ss_insertion_humanizer_create },
	{ 0x0300, ss_insertion_rotary_multi_create },
	{ 0x0400, ss_insertion_guitar_multi_1_create },
	{ 0x0401, ss_insertion_guitar_multi_2_create },
	{ 0x0402, ss_insertion_guitar_multi_3_create },
	{ 0x0403, ss_insertion_clean_guitar_multi_1_create },
	{ 0x0404, ss_insertion_clean_guitar_multi_2_create },
	{ 0x0405, ss_insertion_bass_multi_create },
	{ 0x0406, ss_insertion_rhodes_multi_create },
	{ 0x0500, ss_insertion_keyboard_multi_create }
};

static const size_t INSERTION_EFFECT_COUNT =
sizeof(INSERTION_EFFECT_LIST) / sizeof(INSERTION_EFFECT_LIST[0]);

int8_t ss_efx_control_offset(int depth, int value) {
	const int amount = (depth == 0 ? 1 : depth) - 64;
	/* Truncating division, then the wrap through a signed byte that SCCore.dll
	 * does instead of clamping. */
	int wrapped = ((amount * value) / 63) & 0xff;
	if(wrapped > 127) wrapped -= 256;
	return (int8_t)wrapped;
}

SS_InsertionProcessor *ss_insertion_create(uint32_t type,
                                           uint32_t sample_rate,
                                           uint32_t max_buf_size) {
	ss_init_insertion_pan_tables();

	for(size_t i = 0; i < INSERTION_EFFECT_COUNT; i++) {
		if(INSERTION_EFFECT_LIST[i].type == type) {
			SS_InsertionProcessor *p = INSERTION_EFFECT_LIST[i].create(type, sample_rate,
			                                                           max_buf_size);
			/* Upstream's sendEQSwitch default: on at construction, and its
			 * reset() puts it back on; the per-effect reset()s here leave it
			 * alone, so setting it once on create matches both. */
			if(p) p->send_eq_switch = true;
			return p;
		}
	}
	return NULL;
}
