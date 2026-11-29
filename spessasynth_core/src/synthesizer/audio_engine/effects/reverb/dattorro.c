/**
 * dattorro.c
 * The pre v4.4.11 GS Reverb, restored upstream in v4.4.13 as GS reverb
 * character 8. Port of effects/gs/implementation/dsp/dattorro.ts: khoin's
 * Dattorro reverb (public domain), tuned for Hall 2, with a one second
 * pre-delay line, a pre lowpass, two LFO-modulated feedback tanks read with
 * Catmull-Rom cubic interpolation, and fourteen output taps.
 * All its flaws and inconsistencies are preserved.
 */

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#if __has_include(<spessasynth_core/spessasynth.h>)
#include <spessasynth_core/dattorro.h>
#else
#include "spessasynth/synthesizer/dsp/dattorro.h"
#endif

/* Tuned as the pre v4.4.11 GS Reverb set them for Hall 2. */
enum { delayLineCount = 12, tapCount = 14 };
static const double inputDiffusion1 = 0.75;
static const double inputDiffusion2 = 0.625;
static const double decayDiffusion1 = 0.67;
static const double decayDiffusion2 = 0.69;
static const double damping = 0.1;
static const double excursionRate = 0.5;
static const double excursionDepth = 0.7;

static const double delays[delayLineCount] = {
	0.004771345, 0.003595309, 0.012734787, 0.009307483,
	0.022579886, 0.149625349, 0.060481839, 0.1249958,
	0.030509727, 0.141695508, 0.089244313, 0.106280031
};

static const double tapsSeconds[tapCount] = {
	0.008937872, 0.099929438, 0.064278754, 0.067067639,
	0.066866033, 0.006283391, 0.035818689, 0.011861161,
	0.121870905, 0.041262054, 0.08981553, 0.070931756,
	0.011256342, 0.004065724
};

static void make_delay_line(SS_DattorroReverb *d, double length, int index) {
	const int len = (int)lround(length * d->sampleRate);
	const int pow2 = (int)pow(2.0, ceil(log2((double)len)));
	d->delayBuffers[index] = (float *)calloc((size_t)pow2, sizeof(float));
	d->delayWrite[index] = len - 1;
	d->delayRead[index] = 0;
	d->delayMask[index] = pow2 - 1;
}

SS_DattorroReverb *ss_dattorro_reverb_create(double sampleRate) {
	SS_DattorroReverb *d = (SS_DattorroReverb *)calloc(1, sizeof(*d));
	if(!d) return NULL;
	d->sampleRate = sampleRate;
	/* The class field defaults. */
	d->preLPF = 0.5;
	d->decay = 0.5;
	d->gain = 1;
	/* The pre-delay line is always one second long. */
	d->pDMask = (unsigned)pow(2.0, ceil(log2(sampleRate))) - 1u;
	d->pDelay = (float *)calloc((size_t)d->pDMask + 1, sizeof(float));
	if(!d->pDelay) {
		free(d);
		return NULL;
	}
	for(int i = 0; i < delayLineCount; i++) make_delay_line(d, delays[i], i);
	for(int i = 0; i < tapCount; i++) d->taps[i] = (int)lround(tapsSeconds[i] * sampleRate);
	return d;
}

/* Clears the lines and filters, but not the pointers or the params. */
void ss_dattorro_reverb_clear(SS_DattorroReverb *d) {
	if(!d) return;
	memset(d->pDelay, 0, ((size_t)d->pDMask + 1) * sizeof(float));
	for(int i = 0; i < delayLineCount; i++)
		memset(d->delayBuffers[i], 0, (size_t)(d->delayMask[i] + 1) * sizeof(float));
	d->lp1 = 0;
	d->lp2 = 0;
	d->lp3 = 0;
	d->excPhase1 = 0;
	d->excPhase2 = 0;
}

void ss_dattorro_reverb_free(SS_DattorroReverb *d) {
	if(!d) return;
	for(int i = 0; i < delayLineCount; i++) free(d->delayBuffers[i]);
	free(d->pDelay);
	free(d);
}

void ss_dattorro_reverb_process(SS_DattorroReverb *d, const float *input,
                                float *outputLeft, float *outputRight,
                                int startIndex, int sampleCount) {
	if(!d) return;
	/* Cache everything we can */
	const int pd = (int)d->preDelay;
	const double fi = inputDiffusion1;
	const double si = inputDiffusion2;
	const double dc = d->decay;
	const double ft = decayDiffusion1;
	const double st = decayDiffusion2;
	const double dp = 1.0 - damping;
	const double ex = excursionRate / d->sampleRate;
	const double ed = (excursionDepth * d->sampleRate) / 1000.0;

	double lp1 = d->lp1, lp2 = d->lp2, lp3 = d->lp3;
	double p1 = d->excPhase1, p2 = d->excPhase2;

	const int blockStart = (int)d->pDWrite;
	float *pDelay = d->pDelay;
	const unsigned pDMask = d->pDMask;
	const int *taps = d->taps;
	const double gain = d->gain;

	/* Flattened delays, compared to the original class */
	float *d0 = d->delayBuffers[0];
	int w0 = d->delayWrite[0], r0 = d->delayRead[0], m0 = d->delayMask[0];
	float *d1 = d->delayBuffers[1];
	int w1 = d->delayWrite[1], r1 = d->delayRead[1], m1 = d->delayMask[1];
	float *d2 = d->delayBuffers[2];
	int w2 = d->delayWrite[2], r2 = d->delayRead[2], m2 = d->delayMask[2];
	float *d3 = d->delayBuffers[3];
	int w3 = d->delayWrite[3], r3 = d->delayRead[3], m3 = d->delayMask[3];
	float *d4 = d->delayBuffers[4];
	int w4 = d->delayWrite[4], r4 = d->delayRead[4], m4 = d->delayMask[4];
	float *d5 = d->delayBuffers[5];
	int w5 = d->delayWrite[5], r5 = d->delayRead[5], m5 = d->delayMask[5];
	float *d6 = d->delayBuffers[6];
	int w6 = d->delayWrite[6], r6 = d->delayRead[6], m6 = d->delayMask[6];
	float *d7 = d->delayBuffers[7];
	int w7 = d->delayWrite[7], r7 = d->delayRead[7], m7 = d->delayMask[7];
	float *d8 = d->delayBuffers[8];
	int w8 = d->delayWrite[8], r8 = d->delayRead[8], m8 = d->delayMask[8];
	float *d9 = d->delayBuffers[9];
	int w9 = d->delayWrite[9], r9 = d->delayRead[9], m9 = d->delayMask[9];
	float *d10 = d->delayBuffers[10];
	int w10 = d->delayWrite[10], r10 = d->delayRead[10], m10 = d->delayMask[10];
	float *d11 = d->delayBuffers[11];
	int w11 = d->delayWrite[11], r11 = d->delayRead[11], m11 = d->delayMask[11];

	const double TWO_PI = 6.283185307179586;
	const double preLPF = d->preLPF;

	/* The excursion LFOs are computed by rotating a phasor.
	 * It starts from the exact values every block, so no error accumulates.
	 * Different values for a stereo effect. */
	const double step1 = ex * TWO_PI;
	const double step2 = ex * 6.2847;
	const double stepCos1 = cos(step1), stepSin1 = sin(step1);
	const double stepCos2 = cos(step2), stepSin2 = sin(step2);
	double cos1 = cos(p1), sin1 = sin(p1);
	double cos2 = cos(p2), sin2 = sin(p2);

	for(int i = 0; i < sampleCount; i++) {
		/* Write/read the predelay. Unsigned wraparound and the pow2 mask
		 * match JS's two's complement & on negative indices. */
		pDelay[(unsigned)(blockStart + i) & pDMask] = input[i];
		const double inSample = pDelay[(unsigned)(blockStart + i - pd) & pDMask];

		/* Lowpass filter */
		lp1 += preLPF * (inSample - lp1);

		/* Pre-tank */
		const double read0 = d0[r0];
		double pre = lp1 - fi * read0;
		d0[w0] = (float)pre;

		const double read1 = d1[r1];
		pre = fi * (pre - read1) + read0;
		d1[w1] = (float)pre;

		const double read2 = d2[r2];
		pre = fi * pre + read1 - si * read2;
		d2[w2] = (float)pre;

		const double read3 = d3[r3];
		pre = si * (pre - read3) + read2;
		d3[w3] = (float)pre;

		const double split = si * pre + read3;

		/* Excursions */
		const double exc = ed * (1.0 + cos1);
		const double exc2 = ed * (1.0 + sin2);

		/* Left loop */
		const double read11 = d11[r11];

		/* Inlined cubic read of delay line 4 at exc */
		const double f4 = exc - (double)(int)exc;
		int i4 = (int)exc + r4 - 1;
		const double x4_0 = d4[(unsigned)(i4++) & (unsigned)m4];
		const double x4_1 = d4[(unsigned)(i4++) & (unsigned)m4];
		const double x4_2 = d4[(unsigned)(i4++) & (unsigned)m4];
		const double x4_3 = d4[(unsigned)i4 & (unsigned)m4];
		const double a4 = (3.0 * (x4_1 - x4_2) - x4_0 + x4_3) * 0.5;
		const double b4 = 2.0 * x4_2 + x4_0 - (5.0 * x4_1 + x4_3) * 0.5;
		const double c4 = (x4_2 - x4_0) * 0.5;
		const double readC4 = ((a4 * f4 + b4) * f4 + c4) * f4 + x4_1;

		double temp = split + dc * read11 + ft * readC4;
		d4[w4] = (float)temp; /* Tank diffuse 1 */
		d5[w5] = (float)(readC4 - ft * temp); /* Long delay 1 */

		const double read5 = d5[r5];
		lp2 += dp * (read5 - lp2); /* Damp 1 */

		const double read6 = d6[r6];
		temp = dc * lp2 - st * read6;
		d6[w6] = (float)temp; /* Tank diffuse 2 */
		d7[w7] = (float)(read6 + st * temp); /* Long delay 2 */

		/* Right loop */
		const double read7 = d7[r7];

		/* Inlined cubic read of delay line 8 at exc2 */
		const double f8 = exc2 - (double)(int)exc2;
		int i8 = (int)exc2 + r8 - 1;
		const double x8_0 = d8[(unsigned)(i8++) & (unsigned)m8];
		const double x8_1 = d8[(unsigned)(i8++) & (unsigned)m8];
		const double x8_2 = d8[(unsigned)(i8++) & (unsigned)m8];
		const double x8_3 = d8[(unsigned)i8 & (unsigned)m8];
		const double a8 = (3.0 * (x8_1 - x8_2) - x8_0 + x8_3) * 0.5;
		const double b8 = 2.0 * x8_2 + x8_0 - (5.0 * x8_1 + x8_3) * 0.5;
		const double c8 = (x8_2 - x8_0) * 0.5;
		const double readC8 = ((a8 * f8 + b8) * f8 + c8) * f8 + x8_1;

		temp = split + dc * read7 + ft * readC8;
		d8[w8] = (float)temp; /* Tank diffuse 3 */
		d9[w9] = (float)(readC8 - ft * temp); /* Long delay 3 */

		const double read9 = d9[r9];
		lp3 += dp * (read9 - lp3); /* Damp 2 */

		const double read10 = d10[r10];
		temp = dc * lp3 - st * read10;
		d10[w10] = (float)temp; /* Tank diffuse 4 */
		d11[w11] = (float)(read10 + st * temp); /* Long delay 4 */

		/* Mix down */
		const double leftSample =
			d9[(r9 + taps[0]) & m9] +
			d9[(r9 + taps[1]) & m9] -
			d10[(r10 + taps[2]) & m10] +
			d11[(r11 + taps[3]) & m11] -
			d5[(r5 + taps[4]) & m5] -
			d6[(r6 + taps[5]) & m6] -
			d7[(r7 + taps[6]) & m7];

		const double rightSample =
			d5[(r5 + taps[7]) & m5] +
			d5[(r5 + taps[8]) & m5] -
			d6[(r6 + taps[9]) & m6] +
			d7[(r7 + taps[10]) & m7] -
			d9[(r9 + taps[11]) & m9] -
			d10[(r10 + taps[12]) & m10] -
			d11[(r11 + taps[13]) & m11];

		/* Write out: add in double precision, store as float, like Float32Array */
		const int out = startIndex + i;
		outputLeft[out] = (float)((double)outputLeft[out] + leftSample * gain);
		outputRight[out] = (float)((double)outputRight[out] + rightSample * gain);

		/* Rotate the LFO phasors */
		const double nextCos1 = cos1 * stepCos1 - sin1 * stepSin1;
		sin1 = sin1 * stepCos1 + cos1 * stepSin1;
		cos1 = nextCos1;
		const double nextCos2 = cos2 * stepCos2 - sin2 * stepSin2;
		sin2 = sin2 * stepCos2 + cos2 * stepSin2;
		cos2 = nextCos2;

		/* Advance the delays */
		w0 = (w0 + 1) & m0;
		r0 = (r0 + 1) & m0;
		w1 = (w1 + 1) & m1;
		r1 = (r1 + 1) & m1;
		w2 = (w2 + 1) & m2;
		r2 = (r2 + 1) & m2;
		w3 = (w3 + 1) & m3;
		r3 = (r3 + 1) & m3;
		w4 = (w4 + 1) & m4;
		r4 = (r4 + 1) & m4;
		w5 = (w5 + 1) & m5;
		r5 = (r5 + 1) & m5;
		w6 = (w6 + 1) & m6;
		r6 = (r6 + 1) & m6;
		w7 = (w7 + 1) & m7;
		r7 = (r7 + 1) & m7;
		w8 = (w8 + 1) & m8;
		r8 = (r8 + 1) & m8;
		w9 = (w9 + 1) & m9;
		r9 = (r9 + 1) & m9;
		w10 = (w10 + 1) & m10;
		r10 = (r10 + 1) & m10;
		w11 = (w11 + 1) & m11;
		r11 = (r11 + 1) & m11;
	}

	/* Advance the LFO phases and wrap them */
	p1 = fmod(p1 + step1 * (double)sampleCount, TWO_PI);
	p2 = fmod(p2 + step2 * (double)sampleCount, TWO_PI);

	/* Update the predelay index */
	d->pDWrite = (unsigned)((blockStart + sampleCount) & (int)pDMask);

	/* Save state */
	d->lp1 = lp1;
	d->lp2 = lp2;
	d->lp3 = lp3;
	d->excPhase1 = p1;
	d->excPhase2 = p2;

	d->delayWrite[0] = w0; d->delayRead[0] = r0;
	d->delayWrite[1] = w1; d->delayRead[1] = r1;
	d->delayWrite[2] = w2; d->delayRead[2] = r2;
	d->delayWrite[3] = w3; d->delayRead[3] = r3;
	d->delayWrite[4] = w4; d->delayRead[4] = r4;
	d->delayWrite[5] = w5; d->delayRead[5] = r5;
	d->delayWrite[6] = w6; d->delayRead[6] = r6;
	d->delayWrite[7] = w7; d->delayRead[7] = r7;
	d->delayWrite[8] = w8; d->delayRead[8] = r8;
	d->delayWrite[9] = w9; d->delayRead[9] = r9;
	d->delayWrite[10] = w10; d->delayRead[10] = r10;
	d->delayWrite[11] = w11; d->delayRead[11] = r11;
}
