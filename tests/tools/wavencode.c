/* Generate our TX for one HS mode as a 48 kHz mono WAV.
 * usage: wavencode SPEED_ID out.wav HEXFRAME   (AX.25 frame without FCS) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dw_stubs.h"
#include "hs_modes.h"

static void le(FILE *f, unsigned v, int n) { while (n--) { fputc(v & 0xff, f); v >>= 8; } }

int main(int argc, char **argv)
{
	const hs_mode_t *m; unsigned char frame[512]; int len = 0, i, pad = 4800; FILE *f;
	if (argc < 4 || !(m = hs_mode_for_speed(atoi(argv[1])))) { fprintf(stderr, "usage: %s SPEED_ID out.wav HEXFRAME\n", argv[0]); return 2; }
	for (i = 0; argv[3][2 * i] && argv[3][2 * i + 1] && len < (int)sizeof frame - 2; i++)
		sscanf(&argv[3][2 * i], "%2hhx", &frame[len++]);
	init_HS(0, m->baud, m->upsample, m->framing);
	tx_baudrate[0] = m->baud; txdelay[0] = 150;
	RUHEncode(frame, len, 0);
	if (!(f = fopen(argv[2], "wb"))) { perror(argv[2]); return 1; }
	fwrite("RIFF", 1, 4, f); le(f, 36 + 2 * (ARDOPTXLen[0] + 2 * pad), 4); fwrite("WAVEfmt ", 1, 8, f);
	le(f, 16, 4); le(f, 1, 2); le(f, 1, 2); le(f, 48000, 4); le(f, 96000, 4); le(f, 2, 2); le(f, 16, 2);
	fwrite("data", 1, 4, f); le(f, 2 * (ARDOPTXLen[0] + 2 * pad), 4);
	for (i = 0; i < pad; i++) le(f, 0, 2);
	for (i = 0; i < ARDOPTXLen[0]; i++) le(f, (unsigned short)(ARDOPTXBuffer[0][i] / 2), 2);
	for (i = 0; i < pad; i++) le(f, 0, 2);
	fclose(f);
	fprintf(stderr, "%s: %d samples\n", m->name, ARDOPTXLen[0]);
	return 0;
}
