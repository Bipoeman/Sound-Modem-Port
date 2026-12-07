/* Modem names shown in the GUI and reported over AGW, indexed by SPEED_*.
 * Moved out of sm_main.c so tests can link it. GPL-3.0-or-later. */
#include "UZ7HOStuff.h"

char modes_name[modes_count][MODE_NAME_LEN] =
{
	"AFSK AX.25 300bd","AFSK AX.25 1200bd","AFSK AX.25 600bd","AFSK AX.25 2400bd",
	"BPSK AX.25 1200bd","BPSK AX.25 600bd","BPSK AX.25 300bd","BPSK AX.25 2400bd",
	"QPSK AX.25 4800bd","QPSK AX.25 3600bd","QPSK AX.25 2400bd","BPSK FEC 4x100bd",
	"QPSK V26A 2400bps","8PSK V27 4800bps","QPSK V26B 2400bps", "Not Available",
	"QPSK V26A 600bps", "8PSK 900bps", "FSK G3RUH 4800bd", "FSK G3RUH 9600bd",
	// High-speed modes (UZ7HO HS SoundModem names); must match hs_modes.c
	"FSK G3RUH 2400bd", "FSK G3RUH 19200bd",
	"Manchester 1200bd", "Manchester 2400bd", "Manchester 3600bd", "Manchester 4800bd", "Manchester 7200bd",
	"HAPN 4800bd", "GMSK BeeSat2/4 4800bd", "GMSK GOMX3 19200bd", "GMSK AAUSAT4 9600bd",
	"GMSK LilacSat2 4800bd", "GMSK GOMX1 4800bd", "GMSK GOMX1 2400bd", "GMSK AAUSAT4 2400bd",
	"GMSK GOMX3 4800bd", "GMSK GOMX3 9600bd"
};
