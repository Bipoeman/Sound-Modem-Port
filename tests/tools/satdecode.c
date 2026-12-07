/* Run a 48 kHz mono WAV through one HS satellite mode; print each decoded
 * frame as hex (one per line), the same as the original's KISS payloads.
 * usage: satdecode FILE.wav SPEED_ID */
#include <stdio.h>
#include <stdlib.h>
#include "dw_stubs.h"
#include "hs_modes.h"
#include "hs_sat.h"

static int nframes;
static void sink(int chan, const char *tag, const unsigned char *d, int len)
{
	int i; (void)chan; (void)tag;
	for (i = 0; i < len; i++) printf("%02x", d[i]);
	printf("\n"); nframes++;
}

int main(int argc, char **argv)
{
	const hs_mode_t *m; FILE *f; unsigned char h[44]; short buf[4096]; int n, i;
	if (argc < 3 || !(m = hs_mode_for_speed(atoi(argv[2])))) { fprintf(stderr, "usage: %s file.wav SPEED_ID\n", argv[0]); return 2; }
	if (!(f = fopen(argv[1], "rb")) || fread(h, 1, 44, f) != 44) { perror(argv[1]); return 1; }
	hs_sat_sink = sink;
	init_HS(0, m->baud, m->upsample, m->framing);
	while ((n = (int)fread(buf, 2, 4096, f)) > 0)
		for (i = 0; i < n; i++) dw9600ProcessSample(0, buf[i]);
	for (i = 0; i < 48000; i++) dw9600ProcessSample(0, 0);
	fprintf(stderr, "%s: %d frame(s)\n", m->name, nframes);
	return 0;
}
