/* Portable helpers completing the libfec subset (see fec.h).
 * Parity table, K=7 r=1/2 encoder, CCSDS RS(255,223) dual-basis
 * wrappers and the CCSDS pseudo-randomizer.
 * LGPL-2.1, derived from libfec by Phil Karn, KA9Q.
 */
#include <string.h>
#include <stdlib.h>
#include "fec.h"
#include "ccsds_tal.h"

/* Parity of each byte value, built at compile time. */
#define P2(n) n, n ^ 1, n ^ 1, n
#define P4(n) P2(n), P2(n ^ 1), P2(n ^ 1), P2(n)
#define P6(n) P4(n), P4(n ^ 1), P4(n ^ 1), P4(n)
const unsigned char Partab[256] = { P6(0), P6(1), P6(1), P6(0) };

int encode_viterbi27(const unsigned char *data, int nbits, unsigned char *syms, const int polys[2])
{
	int p0 = polys ? polys[0] : V27POLYA;
	int p1 = polys ? polys[1] : V27POLYB;
	unsigned int sr = 0;
	int i, n = 0;

	for (i = 0; i < nbits + 6; i++)
	{
		int bit = (i < nbits) ? (data[i >> 3] >> (7 - (i & 7))) & 1 : 0;

		sr = (sr << 1) | bit;
		syms[n++] = ((p0 < 0) ^ parity(sr & abs(p0))) ? 255 : 0;
		syms[n++] = ((p1 < 0) ^ parity(sr & abs(p1))) ? 255 : 0;
	}
	return n;
}

/* CCSDS RS(255,223): GF(2^8) poly 0x187, fcr 112, prim 11, 32 roots.
 * A single unshortened instance is used; shortened blocks are handled
 * by zero-filling the virtual leading symbols, which keeps this
 * reentrant once the instance exists. */
#define CCSDS_NN 255
#define CCSDS_NROOTS 32
static void *ccsds_rs;

static void *get_ccsds_rs(void)
{
	if (!ccsds_rs)
		ccsds_rs = init_rs_char(8, 0x187, 112, 11, CCSDS_NROOTS, 0);
	return ccsds_rs;
}

void encode_rs_ccsds(const unsigned char *data, unsigned char *parity, int pad)
{
	unsigned char cdata[CCSDS_NN - CCSDS_NROOTS];
	int i;

	memset(cdata, 0, pad);
	for (i = 0; i < CCSDS_NN - CCSDS_NROOTS - pad; i++)
		cdata[pad + i] = Tal1tab[data[i]];

	encode_rs_char(get_ccsds_rs(), cdata, parity);

	for (i = 0; i < CCSDS_NROOTS; i++)
		parity[i] = Taltab[parity[i]];
}

int decode_rs_ccsds(unsigned char *data, int *eras_pos, int no_eras, int pad)
{
	unsigned char cdata[CCSDS_NN];
	int i, r;

	memset(cdata, 0, pad);
	for (i = 0; i < CCSDS_NN - pad; i++)
		cdata[pad + i] = Tal1tab[data[i]];

	/* Erasure positions are given relative to the shortened block. */
	if (eras_pos)
		for (i = 0; i < no_eras; i++)
			eras_pos[i] += pad;

	r = decode_rs_char(get_ccsds_rs(), cdata, eras_pos, no_eras);

	if (eras_pos)
		for (i = 0; i < no_eras; i++)
			eras_pos[i] -= pad;

	if (r > 0)
		for (i = 0; i < CCSDS_NN - pad; i++)
			data[i] = Taltab[cdata[pad + i]];

	return r;
}

void encode_rs_8(const unsigned char *data, unsigned char *parity, int pad)
{
	unsigned char cdata[CCSDS_NN - CCSDS_NROOTS];

	memset(cdata, 0, pad);
	memcpy(cdata + pad, data, CCSDS_NN - CCSDS_NROOTS - pad);
	encode_rs_char(get_ccsds_rs(), cdata, parity);
}

int decode_rs_8(unsigned char *data, int *eras_pos, int no_eras, int pad)
{
	unsigned char cdata[CCSDS_NN];
	int i, r;

	memset(cdata, 0, pad);
	memcpy(cdata + pad, data, CCSDS_NN - pad);

	if (eras_pos)
		for (i = 0; i < no_eras; i++)
			eras_pos[i] += pad;

	r = decode_rs_char(get_ccsds_rs(), cdata, eras_pos, no_eras);

	if (eras_pos)
		for (i = 0; i < no_eras; i++)
			eras_pos[i] -= pad;

	if (r > 0)
		memcpy(data, cdata + pad, CCSDS_NN - pad);
	return r;
}

/* LFSR for h(x) = x^8+x^7+x^5+x^3+1, seed all ones. Tap mask 0x95
 * reproduces the CCSDS sequence FF 48 0E C0 9A 0D 70 BC ... */
void ccsds_generate_sequence(unsigned char *seq, int len)
{
	unsigned int s = 0xFF;
	int i, j;

	for (i = 0; i < len; i++)
	{
		unsigned int b = 0;

		for (j = 0; j < 8; j++)
		{
			b = (b << 1) | ((s >> 7) & 1);
			s = ((s << 1) | parityb((unsigned char)(s & 0x95))) & 0xFF;
		}
		seq[i] = (unsigned char)b;
	}
}

void ccsds_xor_sequence(unsigned char *buf, int len)
{
	unsigned int s = 0xFF;
	int i, j;

	for (i = 0; i < len; i++)
	{
		unsigned int b = 0;

		for (j = 0; j < 8; j++)
		{
			b = (b << 1) | ((s >> 7) & 1);
			s = ((s << 1) | parityb((unsigned char)(s & 0x95))) & 0xFF;
		}
		buf[i] ^= (unsigned char)b;
	}
}
