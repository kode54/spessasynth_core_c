/*
 * enums.h
 * The XG effect enums: the blocks a type runs in, the Dry/Wet laws, and how a
 * shaped room's dimensions decay. Port of upstream effects/xg/implementation/dsp/enums.ts.
 */
#ifndef SS_XG_DSP_ENUMS_H
#define SS_XG_DSP_ENUMS_H

/* The blocks an XG type can run in. The MU2000 runs some types differently per block. */
typedef enum {
	SS_XG_BLOCK_REVERB = 0,
	SS_XG_BLOCK_CHORUS = 1,
	SS_XG_BLOCK_VARIATION = 2,
	SS_XG_BLOCK_INSERTION = 3
} SS_XGBlock;

/* The law of a type's Dry/Wet (parameter 10) in the insertion connection; system is all wet. */
typedef enum {
	SS_XG_MIX_NONE = 0,        /* the effect alone (types without Dry/Wet) */
	SS_XG_MIX_BALANCE = 1,
	SS_XG_MIX_EQUAL_POWER = 2
} SS_XGMixLaw;

/* How a shaped room's dimension (WHITE ROOM, TUNNEL, CANYON, BASEMENT) decays vs reverb time. */
typedef enum {
	SS_XG_ROOM_EVEN = 0,
	SS_XG_ROOM_LONGER = 1,
	SS_XG_ROOM_SHORTER = 2
} SS_XGRoomDecay;

#endif /* SS_XG_DSP_ENUMS_H */
