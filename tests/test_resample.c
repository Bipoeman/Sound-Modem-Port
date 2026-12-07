/* Resampler tests: passband flatness, alias/image rejection, L/R separation. */
#include <math.h>
#include <stdio.h>
#include "resample.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static int failures;
#define CHECK(c, ...) do { printf((c) ? "ok:   " : "FAIL: "); printf(__VA_ARGS__); printf("\n"); if (!(c)) failures++; } while (0)

/* Amplitude of frequency f in x (Goertzel), normalised to a full-scale sine. */
static double tone_amp(const float *x, int n, double f, double fs)
{
	double w = 2 * M_PI * f / fs, c = 2 * cos(w), s0, s1 = 0, s2 = 0;
	int i;
	for (i = 0; i < n; i++) { s0 = x[i] + c * s1 - s2; s2 = s1; s1 = s0; }
	return sqrt(s1 * s1 + s2 * s2 - c * s1 * s2) * 2.0 / n;
}

static double db(double r) { return 20 * log10(r + 1e-12); }

#define N48 48000
static short st[2 * N48];
static float l[N48], r[N48];

static void decim_case(double f_in, double f_meas, double *amp_l, double *amp_r)
{
	int i, n12;
	rs_reset();
	for (i = 0; i < N48; i++) { st[2 * i] = (short)(16000 * sin(2 * M_PI * f_in * i / 48000)); st[2 * i + 1] = 0; }
	n12 = rs_decimate4_stereo(st, N48);
	/* skip filter start-up transient */
	for (i = 0; i < n12 - 100; i++) { l[i] = st[2 * (i + 100)] / 16000.0f; r[i] = st[2 * (i + 100) + 1] / 16000.0f; }
	*amp_l = tone_amp(l, n12 - 100, f_meas, 12000);
	*amp_r = tone_amp(r, n12 - 100, f_meas, 12000);
}

int main(void)
{
	double a, b;
	int i, p;
	short out[4];
	static float y[N48];

	decim_case(1200, 1200, &a, &b);
	CHECK(fabs(db(a)) < 0.2, "decimate: 1200 Hz passes (%.2f dB)", db(a));
	CHECK(db(b) < -80, "decimate: L->R crosstalk (%.1f dB)", db(b));
	decim_case(3600, 3600, &a, &b);
	CHECK(fabs(db(a)) < 0.5, "decimate: 3600 Hz passes (%.2f dB)", db(a));
	decim_case(10000, 2000, &a, &b);
	CHECK(db(a) < -60, "decimate: 10 kHz alias into 2 kHz rejected (%.1f dB)", db(a));
	decim_case(13800, 1800, &a, &b);
	CHECK(db(a) < -60, "decimate: 13.8 kHz alias into 1.8 kHz rejected (%.1f dB)", db(a));

	/* Interpolate a 12 kHz-rate 1200 Hz tone on the right side only. */
	rs_reset();
	for (i = 0; i < N48 / 4; i++)
	{
		short s = (short)(16000 * sin(2 * M_PI * 1200 * i / 12000));
		rs_interpolate4(1, s, out);
		for (p = 0; p < 4; p++) y[4 * i + p] = out[p] / 16000.0f;
	}
	a = tone_amp(y + 400, N48 - 400, 1200, 48000);
	CHECK(fabs(db(a)) < 0.2, "interpolate: 1200 Hz level (%.2f dB)", db(a));
	a = tone_amp(y + 400, N48 - 400, 10800, 48000);
	CHECK(db(a) < -60, "interpolate: image at 10.8 kHz rejected (%.1f dB)", db(a));
	a = tone_amp(y + 400, N48 - 400, 13200, 48000);
	CHECK(db(a) < -60, "interpolate: image at 13.2 kHz rejected (%.1f dB)", db(a));

	printf("%s (%d failures)\n", failures ? "FAILED" : "PASSED", failures);
	return failures != 0;
}
