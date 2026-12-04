/*
 * svf_section.h
 * A second order section as a topology preserving state variable filter (the
 * trapezoidal SVF of Zavalishin and Simper). Its integrator states stay at the
 * signal level, so a design that jumps while audio plays does not pop. Replaces
 * the GS transposed-direct-form biquad. Port of upstream effects/dsp/svf_section.ts.
 */
#ifndef SS_DSP_SVF_SECTION_H
#define SS_DSP_SVF_SECTION_H

typedef struct {
	double sr;
	/* One step's coefficients for prewarped frequency g and damping k. */
	double a1, a2, a3;
	/* Output mix of input, band pass and low pass. */
	double m0, m1, m2;
	/* Integrator states. */
	double s1, s2;
	/* Damping of the last setAnalog design, 0 before the first. */
	double k;
} SS_DSPSVF;

void ss_dsp_svf_init(SS_DSPSVF *s, double sr);
void ss_dsp_svf_off(SS_DSPSVF *s);
/* H(s) = (n2 s^2 + n1 s + n0)/(d2 s^2 + d1 s + d0), s normalized to 2 fs (prewarp). */
void ss_dsp_svf_analog(SS_DSPSVF *s, double n2, double n1, double n0,
                       double d2, double d1, double d0);
/* Take the design another section was just set to (no band-pass state scaling). */
void ss_dsp_svf_follow(SS_DSPSVF *s, const SS_DSPSVF *other);
double ss_dsp_svf_process(SS_DSPSVF *s, double x);
void ss_dsp_svf_clear(SS_DSPSVF *s);
/* A peaking band; a cut is the exact inverse of the boost, Q belongs to the boost. */
void ss_dsp_svf_peaking(SS_DSPSVF *s, double frequency, double q, double gainDb);
/* H(s) = (s^2 + s wz/qz + wz^2)/(s^2 + s wp/qp + wp^2), unity at Nyquist. */
void ss_dsp_svf_pole_zero(SS_DSPSVF *s, double pole, double poleQ, double zero, double zeroQ);
double ss_dsp_svf_prewarp(const SS_DSPSVF *s, double frequency);
/* Set the poles and output mix directly (used by the Chamberlin band pass). */
void ss_dsp_svf_mix(SS_DSPSVF *s, double g, double k, double m0, double m1, double m2);

#endif /* SS_DSP_SVF_SECTION_H */
