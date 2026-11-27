/*
 * drum_lsb_test.c
 * C mirror of upstream tests/soundbank/drum_lsb_test.ts (c55a08c + 5272213):
 * GS drum kits of one program told apart by bank LSB (the SC map) and MSB
 * (GM2 kits), plus the melodic capital-in-map preference.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if __has_include(<spessasynth_core/spessasynth.h>)
#include <spessasynth_core/spessasynth.h>
#else
#include "spessasynth/spessasynth.h"
#endif

static int failed = 0;

static void check(const char *name, int cond) {
	printf("%s %s\n", cond ? "ok  " : "FAIL", name);
	if(!cond) failed++;
}

static SS_BasicPreset kit(uint8_t msb, uint8_t lsb, const char *name) {
	SS_BasicPreset p;
	memset(&p, 0, sizeof(p));
	p.program = 0;
	p.bank_msb = msb;
	p.bank_lsb = lsb;
	p.is_gm_gs_drum = true;
	strncpy(p.name, name, sizeof(p.name) - 1);
	return p;
}

int main(void) {
	SS_BasicPreset presets[4] = {
		kit(0, 0, "SC-55"),
		kit(0, 2, "SC-88"),
		kit(0, 3, "SC-88Pro"),
		kit(120, 0, "GM2")
	};
	SS_FilteredBank fb;
	memset(&fb, 0, sizeof(fb));
	fb.presets = presets;
	fb.preset_count = 4;
	SS_FilteredBank *fbanks[1] = { &fb };

	SS_BasicPreset *p;
	p = ss_filtered_banks_find_preset(fbanks, 1, 9, 0, 0, 0, SS_SYSTEM_GS, true);
	check("LSB 0 selects the SC-55 kit", p && strcmp(p->name, "SC-55") == 0);
	p = ss_filtered_banks_find_preset(fbanks, 1, 9, 0, 0, 2, SS_SYSTEM_GS, true);
	check("LSB 2 selects the SC-88 kit", p && strcmp(p->name, "SC-88") == 0);
	p = ss_filtered_banks_find_preset(fbanks, 1, 9, 0, 0, 3, SS_SYSTEM_GS, true);
	check("LSB 3 selects the SC-88Pro kit", p && strcmp(p->name, "SC-88Pro") == 0);
	p = ss_filtered_banks_find_preset(fbanks, 1, 9, 0, 0, 9, SS_SYSTEM_GS, true);
	check("unknown LSB still finds a kit", p && p->program == 0);
	p = ss_filtered_banks_find_preset(fbanks, 1, 9, 0, 5, 2, SS_SYSTEM_GS, true);
	check("junk MSB still finds the LSB kit", p && strcmp(p->name, "SC-88") == 0);
	p = ss_filtered_banks_find_preset(fbanks, 1, 9, 0, 120, 0, SS_SYSTEM_GS, true);
	check("MSB 120 selects the GM2 kit", p && strcmp(p->name, "GM2") == 0);
	p = ss_filtered_banks_find_preset(fbanks, 1, 9, 0, 0, 0, SS_SYSTEM_GS, true);
	check("MSB 0 LSB 0 selects the default kit", p && strcmp(p->name, "SC-55") == 0);

	/* Melodic: the capital tone of the requested LSB map beats a variation
	 * with the requested MSB (9b66d74). */
	SS_BasicPreset melodic[2];
	memset(melodic, 0, sizeof(melodic));
	melodic[0].program = 1;
	melodic[0].bank_msb = 0;
	melodic[0].bank_lsb = 2;
	strncpy(melodic[0].name, "capital", sizeof(melodic[0].name) - 1);
	melodic[1].program = 1;
	melodic[1].bank_msb = 8;
	melodic[1].bank_lsb = 2;
	strncpy(melodic[1].name, "variation", sizeof(melodic[1].name) - 1);
	SS_FilteredBank mfb;
	memset(&mfb, 0, sizeof(mfb));
	mfb.presets = melodic;
	mfb.preset_count = 2;
	SS_FilteredBank *mfbanks[1] = { &mfb };

	p = ss_filtered_banks_find_preset(mfbanks, 1, 0, 1, 8, 2, SS_SYSTEM_GS, false);
	check("exact melodic match wins", p && strcmp(p->name, "variation") == 0);
	p = ss_filtered_banks_find_preset(mfbanks, 1, 0, 1, 9, 2, SS_SYSTEM_GS, false);
	check("missing variation stays in its map (capital preferred)",
	      p && strcmp(p->name, "capital") == 0);

	printf("\n%s\n", failed ? "FAILED" : "all checks passed");
	return failed ? 1 : 0;
}