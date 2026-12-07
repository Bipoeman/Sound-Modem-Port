/* Decode a 48 kHz WAV (16-bit PCM, mono or stereo, left channel used)
 * with the HS baseband demodulator for one mode and print frames.
 * usage: wavdecode FILE.wav SPEED_ID [invert]   (SPEED_* index, see hs_modes.c) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dw_stubs.h"
#include "hs_modes.h"

int main(int argc, char **argv)
{
	FILE *f; unsigned char h[44]; short buf[4096]; int ch, n, i, inv, nch;
	const hs_mode_t *m;
	if (argc < 3 || !(m = hs_mode_for_speed(atoi(argv[2])))) { fprintf(stderr, "usage: %s file.wav SPEED_ID [invert]\n", argv[0]); return 2; }
	inv = argc > 3 && !strcmp(argv[3], "invert");
	if (!(f = fopen(argv[1], "rb")) || fread(h, 1, 44, f) != 44) { perror(argv[1]); return 1; }
	nch = h[22] | (h[23] << 8);
	if ((h[24] | (h[25] << 8) | (h[26] << 16)) != 48000) { fprintf(stderr, "need 48000 Hz\n"); return 1; }
	init_HS(0, m->baud, m->upsample, m->framing);
	fprintf(stderr, "%s\n", m->name);
	while ((n = (int)fread(buf, 2 * nch, 4096 / nch, f)) > 0)
		for (i = 0; i < n; i++) dw9600ProcessSample(0, (short)(inv ? -buf[i * nch] : buf[i * nch]));
	for (ch = 0; ch < detect_list[0].Count; ch++)
	{
		string *s = detect_list[0].Items[ch];
		printf("frame %d (%d bytes incl FCS): ", ch, s->Length);
		for (i = 0; i < s->Length; i++) printf("%02x", s->Data[i]);
		printf("\n");
	}
	printf("%d frame(s)\n", detect_list[0].Count);
	return detect_list[0].Count ? 0 : 1;
}
