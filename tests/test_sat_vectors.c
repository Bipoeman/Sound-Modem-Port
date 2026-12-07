/* Decode public satellite recordings and compare with the frames UZ7HO HS
 * SoundModem 0.27 output for them (tests/vectors/sat/README.md).
 * usage: test_sat_vectors VECTOR_DIR */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dw_stubs.h"
#include "hs_modes.h"
#include "hs_sat.h"

static char got[32][600];
static int ngot;

static void sink(int chan, const char *tag, const unsigned char *d, int len)
{
	int i; (void)chan; (void)tag;
	if (ngot >= 32 || len > 290) return;
	for (i = 0; i < len; i++) sprintf(&got[ngot][2 * i], "%02x", d[i]);
	ngot++;
}

int main(int argc, char **argv)
{
	static const struct { const char *name; int speed, min_frames; } v[] = {
		{ "aausat_4", SPEED_AAUSAT4_2400, 1 }, { "gomx_1", SPEED_GOMX1_4800, 1 }, { "gomx_3", SPEED_GOMX3_19200, 10 },
		{ "lilacsat2_synth", SPEED_LILACSAT2_4800, 2 }, { "beesat_synth", SPEED_BEESAT4800, 1 } };
	int t, failures = 0;
	char path[1024], line[1024];

	if (argc < 2) { fprintf(stderr, "usage: %s VECTOR_DIR\n", argv[0]); return 2; }
	hs_sat_sink = sink;
	for (t = 0; t < (int)(sizeof v / sizeof v[0]); t++)
	{
		const hs_mode_t *m = hs_mode_for_speed(v[t].speed);
		FILE *f; unsigned char h[44]; short buf[4096]; int n, i, matched = 0, expected = 0, j;

		ngot = 0;
		snprintf(path, sizeof path, "%s/%s.wav", argv[1], v[t].name);
		if (!(f = fopen(path, "rb")) || fread(h, 1, 44, f) != 44) { printf("FAIL: cannot read %s\n", path); failures++; continue; }
		init_HS(0, m->baud, m->upsample, m->framing);
		while ((n = (int)fread(buf, 2, 4096, f)) > 0)
			for (i = 0; i < n; i++) dw9600ProcessSample(0, buf[i]);
		for (i = 0; i < 48000; i++) dw9600ProcessSample(0, 0);
		fclose(f);

		/* every frame we output must be one the original output */
		snprintf(path, sizeof path, "%s/%s.uz7ho_output.hex", argv[1], v[t].name);
		if (!(f = fopen(path, "r"))) { printf("FAIL: cannot read %s\n", path); failures++; continue; }
		while (fgets(line, sizeof line, f))
		{
			line[strcspn(line, "\r\n")] = 0;
			if (!*line) continue;
			expected++;
			for (j = 0; j < ngot; j++)
				if (!strcmp(got[j], line)) { matched++; break; }
		}
		fclose(f);
		printf("%s %s on %s.wav: %d frame(s), %d byte-identical to the original's %d\n",
		       (matched == ngot && matched >= v[t].min_frames) ? "ok:  " : "FAIL:", m->name, v[t].name, ngot, matched, expected);
		if (!(matched == ngot && matched >= v[t].min_frames)) failures++;
	}
	printf("%s (%d failures)\n", failures ? "FAILED" : "PASSED", failures);
	return failures != 0;
}
