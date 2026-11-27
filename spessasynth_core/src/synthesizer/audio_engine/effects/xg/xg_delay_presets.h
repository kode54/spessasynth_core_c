#ifndef SS_XG_DELAY_PRESETS_H
#define SS_XG_DELAY_PRESETS_H
/* Generated from upstream variation delay presets. */
static const uint16_t XG_VAR_PRESET_DELAY_LCR_WORDS[106] = { 128, 0, 0, 128, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 512, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 256 };
static const uint16_t XG_VAR_PRESET_DELAY_LCR_DEFAULTS[16] = { 3333, 1667, 5000, 5000, 74, 100, 10, 0, 0, 32, 0, 60, 28, 64, 46, 64 };
static const uint16_t XG_VAR_PRESET_DELAY_LR_WORDS[106] = { 128, 0, 0, 128, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 512, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 256 };
static const uint16_t XG_VAR_PRESET_DELAY_LR_DEFAULTS[16] = { 2500, 3750, 3752, 3750, 87, 10, 0, 0, 0, 32, 0, 60, 28, 64, 46, 64 };
static const uint16_t XG_VAR_PRESET_ECHO_WORDS[106] = { 128, 0, 0, 128, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 512, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 16384, 0, 0, 256 };
static const uint16_t XG_VAR_PRESET_ECHO_DEFAULTS[16] = { 1700, 80, 1780, 80, 10, 1700, 1780, 0, 0, 40, 0, 60, 28, 64, 46, 64 };
static const uint16_t XG_VAR_PRESET_CROSS_DELAY_WORDS[106] = { 128, 0, 0, 128, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 512, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 256 };
static const uint16_t XG_VAR_PRESET_CROSS_DELAY_DEFAULTS[16] = { 1700, 1750, 111, 1, 10, 0, 0, 0, 0, 32, 0, 60, 28, 64, 46, 64 };

typedef struct { uint32_t type; const uint16_t *words; size_t word_count; const uint16_t *defaults; } XGVariationPresetDef;
static const XGVariationPresetDef XG_DELAY_PRESETS[] = {
  { 0x0500, XG_VAR_PRESET_DELAY_LCR_WORDS, 106, XG_VAR_PRESET_DELAY_LCR_DEFAULTS },
  { 0x0600, XG_VAR_PRESET_DELAY_LR_WORDS, 106, XG_VAR_PRESET_DELAY_LR_DEFAULTS },
  { 0x0700, XG_VAR_PRESET_ECHO_WORDS, 106, XG_VAR_PRESET_ECHO_DEFAULTS },
  { 0x0800, XG_VAR_PRESET_CROSS_DELAY_WORDS, 106, XG_VAR_PRESET_CROSS_DELAY_DEFAULTS },
};
#endif
