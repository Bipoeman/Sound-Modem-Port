/* High-speed (48 kHz baseband) modes from UZ7HO High-Speed SoundModem 0.27,
 * merged into the QtSoundModem mode list.
 * Part of SoundModem Port, GPL-3.0-or-later.
 */
#ifndef HS_MODES_H
#define HS_MODES_H

#ifdef __cplusplus
extern "C" {
#endif

/* Line coding / framing used on top of the shared baseband modem. */
typedef enum
{
	HS_FRAMING_G3RUH = 0,	/* AX.25 HDLC, NRZI, G3RUH scrambler (upstream RUH path) */
	HS_FRAMING_MANCHESTER,
	HS_FRAMING_HAPN,
	HS_FRAMING_BEESAT,		/* Mobitex-NX */
	HS_FRAMING_GOMX1,
	HS_FRAMING_GOMX3,		/* GomSpace AX100 ASM+Golay */
	HS_FRAMING_AAUSAT4,
	HS_FRAMING_LILACSAT2,
} hs_framing_t;

typedef struct
{
	int speed;				/* SPEED_* index in modes_name[] */
	const char *name;		/* Same text as the original HS SoundModem */
	int baud;
	int upsample;			/* Demodulator upsampling factor at 48 kHz */
	hs_framing_t framing;
	int hs_index;			/* ModemTypeN value in hs_soundmodem.ini */
	int implemented;		/* 0 = listed but not yet available */
} hs_mode_t;

/* Mode descriptor for a SPEED_* value, or NULL if it is not a 48 kHz mode. */
const hs_mode_t *hs_mode_for_speed(int speed);

/* True if this SPEED_* needs the sound card at 48 kHz. */
int hs_speed_needs_48k(int speed);

/* True if a SPEED_* is selectable (standard modes always are). */
int hs_speed_available(int speed);

/* Map a hs_soundmodem.ini ModemTypeN value to a SPEED_*, or -1. */
int hs_speed_from_hs_index(int hs_index);

/* With the Qt Multimedia sound backend (macOS) the sound card always runs at
 * 48 kHz: every Core Audio device supports it, and 12 kHz modems go through
 * the 48k<->12k resampler. UDP sound (SoundMode 3) keeps the normal rule. */
#ifdef SMP_QT_AUDIO
#define SMP_CARD_ALWAYS_48K 1
#else
#define SMP_CARD_ALWAYS_48K 0
#endif

/* Framing in use on each channel (valid when modem_mode is MODE_RUH). */
extern hs_framing_t hs_framing[4];

#ifdef __cplusplus
}
#endif

#endif
