/*
 * effect_list.h
 * The XG effect type registry: every type of each block. Port of upstream
 * effects/xg/implementation/dsp/effect_list.ts. The full type lists are filled in as
 * the effect families are ported (stage 4); the universal types anchor each block now.
 */
#ifndef SS_XG_DSP_EFFECT_LIST_H
#define SS_XG_DSP_EFFECT_LIST_H

#include <stddef.h>
#include "xg_effect.h"

typedef struct { uint32_t type; SS_XGEffectCreate create; } SS_XGEffectEntry;

extern const SS_XGEffectEntry SS_XG_REVERB_TYPES[];
extern const size_t SS_XG_REVERB_TYPE_COUNT;
extern const SS_XGEffectEntry SS_XG_CHORUS_TYPES[];
extern const size_t SS_XG_CHORUS_TYPE_COUNT;
extern const SS_XGEffectEntry SS_XG_VARIATION_TYPES[];
extern const size_t SS_XG_VARIATION_TYPE_COUNT;
extern const SS_XGEffectEntry SS_XG_INSERTION_TYPES[];
extern const size_t SS_XG_INSERTION_TYPE_COUNT;

#endif /* SS_XG_DSP_EFFECT_LIST_H */
