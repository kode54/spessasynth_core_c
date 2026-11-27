#ifndef SS_XG_DIST_PRESETS_H
#define SS_XG_DIST_PRESETS_H
static const uint16_t XG_DIST_PRESET_DISTORTION_WORDS[106] = { 512, 512, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 256, 0, 0 };
static const uint16_t XG_DIST_PRESET_DISTORTION_DEFAULTS[16] = { 40, 20, 72, 53, 48, 0, 43, 74, 10, 127, 120, 0, 0, 0, 0, 0 };
static const uint16_t XG_DIST_PRESET_OVERDRIVE_WORDS[106] = { 512, 512, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 256, 0, 0 };
static const uint16_t XG_DIST_PRESET_OVERDRIVE_DEFAULTS[16] = { 29, 24, 68, 45, 55, 0, 41, 72, 10, 127, 104, 0, 0, 0, 0, 0 };
static const uint16_t XG_DIST_PRESET_AMP_SIM_WORDS[106] = { 512, 512, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 256, 0, 0 };
static const uint16_t XG_DIST_PRESET_AMP_SIM_DEFAULTS[16] = { 39, 1, 48, 55, 0, 0, 0, 0, 0, 127, 112, 0, 0, 0, 0, 0 };

typedef struct { uint32_t type; const uint16_t *words; size_t word_count; const uint16_t *defaults; } XGDistPresetDef;
static const XGDistPresetDef XG_DIST_PRESETS[] = {
  { 0x4900, XG_DIST_PRESET_DISTORTION_WORDS, 106, XG_DIST_PRESET_DISTORTION_DEFAULTS },
  { 0x4a00, XG_DIST_PRESET_OVERDRIVE_WORDS, 106, XG_DIST_PRESET_OVERDRIVE_DEFAULTS },
  { 0x4b00, XG_DIST_PRESET_AMP_SIM_WORDS, 106, XG_DIST_PRESET_AMP_SIM_DEFAULTS },
};
#endif
