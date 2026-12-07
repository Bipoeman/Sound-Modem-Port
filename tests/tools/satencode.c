/* Test-signal generator for the HS satellite framings (the port itself is
 * receive-only, like the original). Writes a 48 kHz mono WAV holding one
 * frame and prints the payload the receiver should output (hex).
 * usage: satencode aausat4|u482c|ax100 BAUD out.wav [afgmsk]
 *   afgmsk: put the NRZ on a 3600 Hz FSK audio subcarrier (GOMX-1 style),
 *   bit 1 = lower tone (2400 Hz at 4800 bd), as GOMX-1 sends. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "fec.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static unsigned char bits[40000];
static int nb;

static void put_bits(uint64_t v, int n) { while (n--) bits[nb++] = (v >> n) & 1; }
static void put_bytes(const unsigned char *d, int n) { int i; for (i = 0; i < n; i++) put_bits(d[i], 8); }

static const uint16_t GOLAY_B[12] = { 0x8ED, 0x1DB, 0x3B5, 0x769, 0xED1, 0xDA3,
                                      0xB47, 0x68F, 0xD1D, 0xA3B, 0x477, 0xFFE };
static uint32_t golay24(uint32_t d)
{
	uint32_t p = 0; int i, j, c;
	for (i = 0; i < 12; i++) { c = 0; for (j = 0; j < 12; j++) c ^= ((GOLAY_B[i] & d) >> j) & 1; p |= (uint32_t)c << (11 - i); }
	return (p << 12) | d;
}

static void le(FILE *f, unsigned v, int n) { while (n--) { fputc(v & 0xff, f); v >>= 8; } }

int main(int argc, char **argv)
{
	unsigned char payload[223], blk[255];
	int baud, i, k, n, afgmsk;
	unsigned int rng = 0x1234567u;
	FILE *f; long nsamp; double spb, ph = 0;

	if (argc < 4) { fprintf(stderr, "usage: %s aausat4|u482c|ax100 BAUD out.wav [afgmsk]\n", argv[0]); return 2; }
	baud = atoi(argv[2]); afgmsk = argc > 4 && !strcmp(argv[4], "afgmsk");
	for (i = 0; i < 223; i++) { rng = rng * 1103515245u + 12345u; payload[i] = (unsigned char)(rng >> 16); }
	payload[0] = 0x01; payload[1] = 0x80; payload[2] = 0xa7; payload[3] = 0x82;	/* CSP-like header */

	for (i = 0; i < 64; i++) put_bits(i & 1, 1);			/* 0101 preamble */

	if (!strcmp(argv[1], "aausat4"))
	{
		static unsigned char syms[2 * (992 + 6)];
		memcpy(blk, payload, 92);
		encode_rs_8(blk, blk + 92, 255 - 124);
		ccsds_xor_sequence(blk, 124);
		put_bits(0x4F5A34435542ULL, 48);
		put_bits(0x59, 8);						/* FSM: long frame */
		{ int polys[2] = { V27POLYB, -V27POLYA }; n = encode_viterbi27(blk, 992, syms, polys); }
		for (i = 0; i < n; i++) put_bits(syms[i] >> 7, 1);
		put_bits(0, 4);							/* pad to 250 bytes */
		for (i = 0; i < 92; i++) printf("%02x", payload[i]);
	}
	else if (!strcmp(argv[1], "u482c"))
	{
		int len = 100 + 32;						/* RS + scrambler, no Viterbi */
		memcpy(blk, payload, 100);
		encode_rs_8(blk, blk + 100, 255 - len);
		ccsds_xor_sequence(blk, len);
		put_bits(0xC3AA6655ULL, 32);
		put_bits(golay24((0x6u << 8) | (unsigned)len), 24);
		put_bytes(blk, len);
		/* expected output: CSP header byte-reversed, as the original does */
		printf("%02x%02x%02x%02x", payload[3], payload[2], payload[1], payload[0]);
		for (i = 4; i < 100; i++) printf("%02x", payload[i]);
	}
	else if (!strcmp(argv[1], "ax100"))
	{
		int len = 100 + 32;						/* RS codeword */
		unsigned int sr = 0;
		int start = nb;
		memcpy(blk, payload, 100);
		encode_rs_8(blk, blk + 100, 255 - len);
		put_bits(0x930B51DEULL, 32);
		put_bits((unsigned)(len + 1), 8);
		put_bytes(blk, len);
		/* G3RUH multiplicative scrambler from the sync onwards; seeded
		 * from the preamble so the receiver's descrambler is in sync */
		for (i = start - 17; i < start; i++) sr = (sr << 1) | bits[i];
		for (i = start; i < nb; i++)
		{
			int o = bits[i] ^ ((sr >> 11) & 1) ^ ((sr >> 16) & 1);
			sr = (sr << 1) | o;
			bits[i] = o;
		}
		printf("%02x%02x%02x%02x", payload[3], payload[2], payload[1], payload[0]);
		for (i = 4; i < 100; i++) printf("%02x", payload[i]);
	}
	else { fprintf(stderr, "unknown framing\n"); return 2; }
	printf("\n");
	for (i = 0; i < 64; i++) put_bits(i & 1, 1);			/* tail */

	/* NRZ with raised-cosine transitions, 4800 samples of silence each side */
	spb = 48000.0 / baud;
	nsamp = (long)(nb * spb) + 9600;
	if (!(f = fopen(argv[3], "wb"))) { perror(argv[3]); return 1; }
	fwrite("RIFF", 1, 4, f); le(f, 36 + 2 * nsamp, 4); fwrite("WAVEfmt ", 1, 8, f);
	le(f, 16, 4); le(f, 1, 2); le(f, 1, 2); le(f, 48000, 4); le(f, 96000, 4); le(f, 2, 2); le(f, 16, 2);
	fwrite("data", 1, 4, f); le(f, 2 * nsamp, 4);
	for (k = 0; k < nsamp; k++)
	{
		double t = (k - 4800) / spb, v = 0;
		int b = (int)floor(t);
		if (t >= 0 && b < nb)
		{
			/* each transition is a half cosine spanning +/- half a bit
			 * around the bit boundary */
			double fr = t - b, cur = bits[b] ? 1 : -1;
			double prv = b > 0 ? (bits[b - 1] ? 1 : -1) : cur;
			double nxt = b + 1 < nb ? (bits[b + 1] ? 1 : -1) : cur;
			if (fr < 0.5)
				v = prv + (cur - prv) * 0.5 * (1 - cos(M_PI * (fr + 0.5)));
			else
				v = cur + (nxt - cur) * 0.5 * (1 - cos(M_PI * (fr - 0.5)));
		}
		if (afgmsk)
		{
			/* MSK on a subcarrier: tones baud/2 (1) and baud (0), i.e. centre
			 * 0.75*baud (3600 Hz at 4800 bd), deviation baud/4 */
			ph += 2 * M_PI * (0.75 * baud - v * baud / 4.0) / 48000.0;
			v = (t >= 0 && b < nb) ? 0.7 * sin(ph) : 0;
		}
		else
			v *= 0.6;
		le(f, (unsigned short)(short)(v * 32767), 2);
	}
	fclose(f);
	return 0;
}
