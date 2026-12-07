/* Decode transmissions recorded from the original UZ7HO High-Speed
 * SoundModem 0.27 (tests/vectors/uz7ho_hs027_*.wav). Each holds the same
 * AX.25 UI frame APRS<-N0CALL-1 "TEST 0123456789 the quick brown fox".
 * usage: test_interop_vectors VECTOR_DIR */
#include <stdio.h>
#include <string.h>
#include "dw_stubs.h"
#include "hs_modes.h"

static const unsigned char KNOWN[] = {
	0x82,0xa0,0xa4,0xa6,0x40,0x40,0x60,0x9c,0x60,0x86,0x82,0x98,0x98,0x63,0x03,0xf0,
	'T','E','S','T',' ','0','1','2','3','4','5','6','7','8','9',' ','t','h','e',' ',
	'q','u','i','c','k',' ','b','r','o','w','n',' ','f','o','x' };

static int decode(const char *path, int chan, const hs_mode_t *m)
{
	FILE *f = fopen(path, "rb"); unsigned char h[44]; short buf[4096]; int n, i;
	if (!f || fread(h, 1, 44, f) != 44) { printf("FAIL: cannot read %s\n", path); return 0; }
	init_HS(chan, m->baud, m->upsample, m->framing);
	detect_list[chan].Count = 0;
	while ((n = (int)fread(buf, 2, 4096, f)) > 0)
		for (i = 0; i < n; i++) dw9600ProcessSample(chan, buf[i]);
	for (i = 0; i < 2400; i++) dw9600ProcessSample(chan, 0);
	fclose(f);
	for (i = 0; i < detect_list[chan].Count; i++)
		if (detect_list[chan].Items[i]->Length == (int)sizeof KNOWN + 2 &&
		    !memcmp(detect_list[chan].Items[i]->Data, KNOWN, sizeof KNOWN)) return 1;
	return 0;
}

int main(int argc, char **argv)
{
	static const struct { int speed; const char *file; } v[] = {
		{ SPEED_RUH24, "g3ruh_2400" }, { SPEED_RUH48, "g3ruh_4800" }, { SPEED_RUH96, "g3ruh_9600" },
		{ SPEED_RUH192, "g3ruh_19200" }, { SPEED_MAN1200, "manchester_1200" }, { SPEED_MAN2400, "manchester_2400" },
		{ SPEED_MAN3600, "manchester_3600" }, { SPEED_MAN4800, "manchester_4800" },
		{ SPEED_MAN7200, "manchester_7200" }, { SPEED_HAPN4800, "hapn_4800" } };
	int i, failures = 0;
	char path[1024];

	if (argc < 2) { fprintf(stderr, "usage: %s VECTOR_DIR\n", argv[0]); return 2; }
	for (i = 0; i < (int)(sizeof v / sizeof v[0]); i++)
	{
		const hs_mode_t *m = hs_mode_for_speed(v[i].speed);
		int ok;
		snprintf(path, sizeof path, "%s/uz7ho_hs027_%s.wav", argv[1], v[i].file);
		ok = decode(path, i & 3, m);
		printf("%s %s: original's transmission decoded\n", ok ? "ok:  " : "FAIL:", m->name);
		failures += !ok;
	}
	printf("%s (%d failures)\n", failures ? "FAILED" : "PASSED", failures);
	return failures != 0;
}
