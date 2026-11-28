/*
 * output_lag.c
 * Port of upstream
 * effects/gs/implementation/dsp/blocks/output_lag.ts.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "output_lag.h"
#include "first_order_filter.h"
#include "../hardware.h"

void ss_efx_lag_init(SS_EFXOutputLag *l, double sr, int samples) {
	const double delay = (samples * sr) / SS_GS_HARDWARE_RATE;
	l->whole = (int)round(delay);
	l->a = NULL; l->inputs = NULL; l->outputs = NULL; l->order = 0;
	if(fabs(delay - l->whole) < 1e-9) {
		l->use_line = true;
		ss_gs_delay_init(&l->line, l->whole);
	} else {
		l->use_line = false;
		const int order = (int)floor(delay) + 1;
		l->order = order;
		l->a = (double *)calloc(order, sizeof(double));
		l->inputs = (double *)calloc(order + 1, sizeof(double));
		l->outputs = (double *)calloc(order, sizeof(double));
		double binomial = 1;
		for(int k = 1; k <= order; k++) {
			binomial = (binomial * (order - k + 1)) / k;
			double p = 1;
			for(int n = 0; n <= order; n++)
				p *= (delay - order + n) / (delay - order + k + n);
			l->a[k - 1] = (k % 2 == 0 ? 1 : -1) * binomial * p;
		}
	}
}
void ss_efx_lag_free(SS_EFXOutputLag *l) {
	if(l->use_line) ss_gs_delay_free(&l->line);
	free(l->a); free(l->inputs); free(l->outputs);
	l->a = l->inputs = l->outputs = NULL;
}
double ss_efx_lag_process(SS_EFXOutputLag *l, double x) {
	if(l->use_line) {
		ss_gs_delay_write(&l->line, (float)x);
		return ss_gs_delay_read(&l->line, l->whole);
	}
	const int order = l->order;
	for(int k = order; k > 0; k--) l->inputs[k] = l->inputs[k - 1];
	l->inputs[0] = x;
	double y = l->inputs[order];
	for(int k = 1; k <= order; k++)
		y += l->a[k - 1] * (l->inputs[order - k] - l->outputs[k - 1]);
	if(fabs(y) < SS_GS_FLUSH) y = 0;
	for(int k = order - 1; k > 0; k--) l->outputs[k] = l->outputs[k - 1];
	l->outputs[0] = y;
	return y;
}
void ss_efx_lag_clear(SS_EFXOutputLag *l) {
	if(l->use_line) ss_gs_delay_clear(&l->line);
	if(l->inputs) memset(l->inputs, 0, (size_t)(l->order + 1) * sizeof(double));
	if(l->outputs) memset(l->outputs, 0, (size_t)l->order * sizeof(double));
}
