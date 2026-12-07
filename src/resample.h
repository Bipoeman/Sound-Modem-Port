/* 48 kHz <-> 12 kHz resampling for running standard (12 kHz) modems
 * alongside high-speed (48 kHz) modems on the same sound card.
 * Part of SoundModem Port, GPL-3.0-or-later.
 */
#ifndef RESAMPLE_H
#define RESAMPLE_H

#ifdef __cplusplus
extern "C" {
#endif

#define RS_FACTOR 4

/* Reset filter state (call when the sample rate mode changes). */
void rs_reset(void);

/* Decimate interleaved stereo 48 kHz audio to 12 kHz in place.
 * Any buffer length works; the 1-in-4 phase is kept across calls.
 * Returns the number of output frames. */
int rs_decimate4_stereo(short *buf, int nFrames48);

/* Interpolate one 12 kHz sample of one stereo side (0 = left, 1 = right)
 * to four 48 kHz samples. */
void rs_interpolate4(int side, short in, short out[RS_FACTOR]);

#ifdef __cplusplus
}
#endif

#endif
