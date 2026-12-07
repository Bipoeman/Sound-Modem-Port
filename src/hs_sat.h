/* Satellite telemetry deframers for the HS SoundModem GMSK modes
 * (receive only, as in the original program).
 * Part of SoundModem Port, GPL-3.0-or-later.
 */
#ifndef HS_SAT_H
#define HS_SAT_H

#ifdef __cplusplus
extern "C" {
#endif

/* Reset deframer state for a channel (call on mode change). */
void hs_sat_reset(int chan, int baud);

/* One demodulated symbol; soft > 0 means '1'. */
void hs_sat_rx_symbol(int chan, float soft);

/* Decoded frames are passed here. The app installs a sink that sends
 * them to KISS clients and the monitor; tests install their own. */
typedef void (*hs_sat_sink_t)(int chan, const char *tag, const unsigned char *data, int len);
extern hs_sat_sink_t hs_sat_sink;

/* Mobitex-NX (BeeSat) 32-bit sync: bit sync + frame sync, as the
 * original's [Mobitex] Sync setting. Default 0xCCCC0EF0. */
extern unsigned int hs_mobitex_sync;

/* GOMX-1 transmits AF-GMSK: MSK on an audio subcarrier. This turns
 * a 48 kHz audio sample into an FM-discriminator (baseband) sample. */
short hs_sat_afgmsk_discriminate(int chan, short sample);

#ifdef __cplusplus
}
#endif

#endif
