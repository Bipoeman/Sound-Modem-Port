/* 48 kHz <-> 12 kHz resampling, see resample.h.
 * Part of SoundModem Port, GPL-3.0-or-later.
 *
 * Replaces upstream's naive "keep every 4th sample" decimation (aliasing
 * 6-24 kHz noise into the modem band) and its sample-duplicating TX
 * upsampler, which wrote only 2 of every 4 stereo frames.
 *
 * One Blackman-windowed sinc low-pass at 48 kHz is shared by both
 * directions: cutoff 5.5 kHz, 96 taps, so the 300 Hz-4 kHz band used by
 * the AFSK/PSK modems passes flat while images/aliases above ~7 kHz are
 * strongly attenuated.
 */
#include <math.h>
#include <string.h>
#include "resample.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define NTAPS 96
#define NPHASE_TAPS (NTAPS / RS_FACTOR)
#define CUTOFF_HZ 5500.0
#define FS_HZ 48000.0

static float h[NTAPS];
static int h_ready;

/* Decimator history per stereo side (48 kHz input samples). */
static float dec_hist[2][NTAPS];
/* Interpolator history per stereo side (12 kHz input samples). */
static float int_hist[2][NPHASE_TAPS];
/* Decimator output phase, kept across calls so buffer sizes need not be multiples of 4. */
static int dec_phase;

static void design(void)
{
	double sum = 0.0;
	int i;

	for (i = 0; i < NTAPS; i++)
	{
		double m = i - (NTAPS - 1) / 2.0;
		double x = 2.0 * CUTOFF_HZ / FS_HZ;
		double sinc = (m == 0.0) ? x : sin(M_PI * x * m) / (M_PI * m);
		double w = 0.42 - 0.5 * cos(2.0 * M_PI * i / (NTAPS - 1))
			+ 0.08 * cos(4.0 * M_PI * i / (NTAPS - 1));
		h[i] = (float)(sinc * w);
		sum += h[i];
	}
	for (i = 0; i < NTAPS; i++)
		h[i] = (float)(h[i] / sum);		/* unity DC gain */

	h_ready = 1;
}

void rs_reset(void)
{
	if (!h_ready)
		design();
	memset(dec_hist, 0, sizeof dec_hist);
	memset(int_hist, 0, sizeof int_hist);
	dec_phase = 0;
}

static short clip16(float v)
{
	if (v > 32767.0f) return 32767;
	if (v < -32768.0f) return -32768;
	return (short)lrintf(v);
}

int rs_decimate4_stereo(short *buf, int nFrames48)
{
	int out = 0, n, side, k;

	if (!h_ready)
		design();

	for (n = 0; n < nFrames48; n++)
	{
		for (side = 0; side < 2; side++)
		{
			memmove(&dec_hist[side][1], &dec_hist[side][0], (NTAPS - 1) * sizeof(float));
			dec_hist[side][0] = buf[2 * n + side];
		}

		if (++dec_phase == RS_FACTOR)
		{
			/* out <= n, so writing in place never overwrites unread input */
			dec_phase = 0;
			for (side = 0; side < 2; side++)
			{
				float acc = 0.0f;

				for (k = 0; k < NTAPS; k++)
					acc += h[k] * dec_hist[side][k];
				buf[2 * out + side] = clip16(acc);
			}
			out++;
		}
	}
	return out;
}

void rs_interpolate4(int side, short in, short out[RS_FACTOR])
{
	int p, k;

	if (!h_ready)
		design();

	memmove(&int_hist[side][1], &int_hist[side][0], (NPHASE_TAPS - 1) * sizeof(float));
	int_hist[side][0] = in;

	/* Zero-stuffing by 4 then filtering: output phase p uses taps p, p+4, ...
	 * Gain of RS_FACTOR restores the level lost by zero stuffing. */
	for (p = 0; p < RS_FACTOR; p++)
	{
		float acc = 0.0f;

		for (k = 0; k < NPHASE_TAPS; k++)
			acc += h[p + RS_FACTOR * k] * int_hist[side][k];
		out[p] = clip16(acc * RS_FACTOR);
	}
}
