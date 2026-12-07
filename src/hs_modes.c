/* High-speed mode table, see hs_modes.h.
 * Part of SoundModem Port, GPL-3.0-or-later.
 *
 * hs_index is the ModemTypeN value used by UZ7HO hs_soundmodem.ini. The
 * order was taken from the mode-name pointer table in hs_soundmodem.exe's
 * data section (a data table, not decompiled code).
 */
#include <stddef.h>
#include "hs_modes.h"
#include "UZ7HOStuff.h"

hs_framing_t hs_framing[4];

static const hs_mode_t hs_modes[] =
{
	/* speed                  name                     baud  ups framing             hs  impl */
	{ SPEED_RUH96,          "FSK G3RUH 9600bd",       9600, 1, HS_FRAMING_G3RUH,      0,  1 },
	{ SPEED_RUH192,         "FSK G3RUH 19200bd",     19200, 4, HS_FRAMING_G3RUH,      1,  1 },
	{ SPEED_MAN1200,        "Manchester 1200bd",      1200, 1, HS_FRAMING_MANCHESTER, 2,  1 },
	{ SPEED_MAN2400,        "Manchester 2400bd",      2400, 1, HS_FRAMING_MANCHESTER, 3,  1 },
	{ SPEED_MAN3600,        "Manchester 3600bd",      3600, 1, HS_FRAMING_MANCHESTER, 4,  1 },
	{ SPEED_MAN4800,        "Manchester 4800bd",      4800, 1, HS_FRAMING_MANCHESTER, 5,  1 },
	{ SPEED_MAN7200,        "Manchester 7200bd",      7200, 4, HS_FRAMING_MANCHESTER, 6,  1 },
	{ SPEED_HAPN4800,       "HAPN 4800bd",            4800, 1, HS_FRAMING_HAPN,       7,  1 },
	{ SPEED_BEESAT4800,     "GMSK BeeSat2/4 4800bd",  4800, 1, HS_FRAMING_BEESAT,     8,  0 },
	{ SPEED_GOMX3_19200,    "GMSK GOMX3 19200bd",    19200, 4, HS_FRAMING_GOMX3,      9,  1 },
	{ SPEED_AAUSAT4_9600,   "GMSK AAUSAT4 9600bd",    9600, 1, HS_FRAMING_AAUSAT4,   10,  1 },
	{ SPEED_LILACSAT2_4800, "GMSK LilacSat2 4800bd",  4800, 1, HS_FRAMING_LILACSAT2, 11,  0 },
	{ SPEED_GOMX1_4800,     "GMSK GOMX1 4800bd",      4800, 1, HS_FRAMING_GOMX1,     12,  1 },
	{ SPEED_GOMX1_2400,     "GMSK GOMX1 2400bd",      2400, 1, HS_FRAMING_GOMX1,     13,  1 },
	{ SPEED_AAUSAT4_2400,   "GMSK AAUSAT4 2400bd",    2400, 1, HS_FRAMING_AAUSAT4,   14,  1 },
	{ SPEED_GOMX3_4800,     "GMSK GOMX3 4800bd",      4800, 1, HS_FRAMING_GOMX3,     15,  1 },
	{ SPEED_RUH48,          "FSK G3RUH 4800bd",       4800, 1, HS_FRAMING_G3RUH,     16,  1 },
	{ SPEED_GOMX3_9600,     "GMSK GOMX3 9600bd",      9600, 1, HS_FRAMING_GOMX3,     17,  1 },
	{ SPEED_RUH24,          "FSK G3RUH 2400bd",       2400, 1, HS_FRAMING_G3RUH,     18,  1 },
};

#define N_HS_MODES ((int)(sizeof hs_modes / sizeof hs_modes[0]))

const hs_mode_t *hs_mode_for_speed(int speed)
{
	int i;

	for (i = 0; i < N_HS_MODES; i++)
		if (hs_modes[i].speed == speed)
			return &hs_modes[i];
	return NULL;
}

int hs_speed_needs_48k(int speed)
{
	return hs_mode_for_speed(speed) != NULL;
}

int hs_speed_available(int speed)
{
	const hs_mode_t *m = hs_mode_for_speed(speed);

	return m == NULL || m->implemented;
}

int hs_speed_from_hs_index(int hs_index)
{
	int i;

	for (i = 0; i < N_HS_MODES; i++)
		if (hs_modes[i].hs_index == hs_index)
			return hs_modes[i].speed;
	return -1;
}
