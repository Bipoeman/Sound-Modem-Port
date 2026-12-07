/* Satellite telemetry deframers, see hs_sat.h.
 * Part of SoundModem Port, GPL-3.0-or-later.
 *
 * Framing follows the public descriptions in gr-satellites (Daniel
 * Estevez, GPL-3.0) and was checked byte-for-byte against the frames
 * UZ7HO HS SoundModem 0.27 outputs for the same recordings
 * (tests/vectors/sat). Each channel searches both bit polarities.
 */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef HS_SAT_DEBUG
#include <stdio.h>
#endif
#include "hs_sat.h"
#include "hs_modes.h"
#include "fec.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

hs_sat_sink_t hs_sat_sink;

static void afgmsk_init(int chan, int baud);

#define MAX_SYMS 8192			/* enough for the longest frame below (power of 2) */

typedef struct
{
	uint64_t sr;				/* last 64 hard bits, newest in bit 0 */
	int collecting;
	int need, have;
	int stage;					/* framing-specific */
	int len, flags;
	unsigned int scr;			/* G3RUH descrambler history (AX100) */
	unsigned int cnt;			/* symbols seen (LilacSat-2 ring index) */
	unsigned int pend[4];		/* LilacSat-2: sync positions awaiting decode */
	int npend;
	unsigned char sym[MAX_SYMS];	/* soft symbols 0..255, 255 = '1' */
} sat_rx_t;

static sat_rx_t sat[4][2];		/* [channel][polarity] */

static int popcount64(uint64_t x)
{
	int n = 0;
	while (x) { x &= x - 1; n++; }
	return n;
}

static void deliver(int chan, const char *tag, const unsigned char *d, int len)
{
	if (hs_sat_sink && len > 0)
		hs_sat_sink(chan, tag, d, len);
}

/* GomSpace frames carry a big-endian CSP header; UZ7HO HS SoundModem
 * outputs it byte-reversed (checked against its KISS output), so do the
 * same for compatibility with clients written for it. */
static void deliver_csp_swapped(int chan, const char *tag, unsigned char *d, int len)
{
	if (len >= 4)
	{
		unsigned char t = d[0]; d[0] = d[3]; d[3] = t;
		t = d[1]; d[1] = d[2]; d[2] = t;
	}
	deliver(chan, tag, d, len);
}

static void pack_hard(const unsigned char *sym, int nbits, unsigned char *out)
{
	int i;

	memset(out, 0, (nbits + 7) / 8);
	for (i = 0; i < nbits; i++)
		if (sym[i] & 0x80)
			out[i >> 3] |= 0x80 >> (i & 7);
}

/* K=7 r=1/2 Viterbi over soft symbols. polys as in libfec (negative =
 * inverted output). The decoder's polynomial table is global, so set it
 * on every call; all users here run in the same receive thread. */
static void viterbi_decode(const unsigned char *sym, int nbits_with_tail, unsigned char *out, int nbits, const int polys[2])
{
	void *vp = create_viterbi27_port(nbits_with_tail);
	int p[2];

	if (!vp)
		return;
	p[0] = polys[0]; p[1] = polys[1];
	set_viterbi27_polynomial_port(p);
	init_viterbi27_port(vp, 0);
	update_viterbi27_blk_port(vp, (unsigned char *)sym, nbits_with_tail);
	chainback_viterbi27_port(vp, out, nbits, 0);
	delete_viterbi27_port(vp);
}

static const int CCSDS_POLYS[2] = { V27POLYB, -V27POLYA };	/* 171, 133 inverted */

/* ---------------- AAUSAT-4 ----------------
 * 48-bit sync, 8-bit FSM (ignored, try both lengths), CCSDS r=1/2 k=7
 * terminated code, CCSDS descrambler, RS(255,223) conventional,
 * shortened to (124,92) long or (63,31) short. */
#define AAU_SYNC 0x4F5A34435542ULL
#define AAU_SYNC_MASK 0xFFFFFFFFFFFFULL
#define AAU_LONG_SYMS 1996
#define AAU_SHORT_SYMS 1020

static int aausat4_try(int chan, const unsigned char *sym, int nsyms, int nbytes)
{
	unsigned char data[124];
	int r;

	viterbi_decode(sym, nsyms / 2, data, nbytes * 8, CCSDS_POLYS);
	ccsds_xor_sequence(data, nbytes);
	r = decode_rs_8(data, NULL, 0, 255 - nbytes);
	if (r < 0)
		return 0;
	deliver(chan, "AAUSAT-4", data, nbytes - 32);
	return 1;
}

static void aausat4_symbol(int chan, sat_rx_t *s, int bit, unsigned char soft)
{
	if (!s->collecting)
	{
		s->sr = (s->sr << 1) | bit;
		if (popcount64((s->sr ^ AAU_SYNC) & AAU_SYNC_MASK) <= 6)
		{
			s->collecting = 1;
			s->have = 0;
			s->need = 8 + AAU_LONG_SYMS;
		}
		return;
	}

	s->sym[s->have++] = soft;
	if (s->have < s->need)
		return;

	s->collecting = 0;
	if (!aausat4_try(chan, s->sym + 8, AAU_LONG_SYMS, 124))
		aausat4_try(chan, s->sym + 8, AAU_SHORT_SYMS, 63);
}

/* ---------------- GomSpace U482C (GOMX-1) / AX100 ASM+Golay ----------------
 * 32-bit sync, Golay(24,12) header: bits 7..0 length, bit 8 Viterbi,
 * bit 9 CCSDS scrambler, bit 10 RS. */
#define U482C_SYNC 0xC3AA6655ULL

static const uint16_t GOLAY_B[12] = { 0x8ED, 0x1DB, 0x3B5, 0x769, 0xED1, 0xDA3,
                                      0xB47, 0x68F, 0xD1D, 0xA3B, 0x477, 0xFFE };

static uint32_t golay24_encode(uint32_t data12)
{
	uint32_t par = 0;
	int i;

	for (i = 0; i < 12; i++)
		par |= (uint32_t)(popcount64(GOLAY_B[i] & data12) & 1) << (11 - i);
	return (par << 12) | data12;
}

/* Minimum-distance decode (corrects up to 3 errors). Returns -1 if more. */
static int golay24_decode(uint32_t rx)
{
	int best = -1, bestd = 4;
	uint32_t d;

	for (d = 0; d < 4096; d++)
	{
		int dist = popcount64(golay24_encode(d) ^ (rx & 0xFFFFFF));
		if (dist < bestd)
		{
			bestd = dist;
			best = (int)d;
		}
	}
	return best;
}

static void u482c_symbol(int chan, sat_rx_t *s, int bit, unsigned char soft, uint64_t sync, const char *tag)
{
	(void)soft;

	if (!s->collecting)
	{
		s->sr = (s->sr << 1) | bit;
		if (popcount64((s->sr ^ sync) & 0xFFFFFFFFULL) <= 4)
		{
			s->collecting = 1;
			s->stage = 0;
			s->have = 0;
			s->need = 24;
		}
		return;
	}

	s->sym[s->have++] = bit ? 255 : 0;
	if (s->have < s->need)
		return;

	if (s->stage == 0)
	{
		uint32_t hdr = 0;
		int i, d;

		for (i = 0; i < 24; i++)
			hdr = (hdr << 1) | (s->sym[i] >> 7);
		d = golay24_decode(hdr);
		if (d < 0 || (d & 0xFF) < 33)
		{
			s->collecting = 0;
			return;
		}
		s->len = d & 0xFF;
		s->flags = d >> 8;
		s->stage = 1;
		s->have = 0;
		s->need = s->len * 8;
		return;
	}

	s->collecting = 0;
	{
		unsigned char data[256];
		int n = s->len, r;

		if (s->flags & 1)
		{
			/* Viterbi, polys 0x6D then 0x4F, neither inverted: decode with
			 * the same table by passing them explicitly. */
			static const int U482C_POLYS[2] = { V27POLYA, V27POLYB };

			n = s->len / 2 - 1;
			viterbi_decode(s->sym, s->len * 4, data, n * 8, U482C_POLYS);
		}
		else
			pack_hard(s->sym, n * 8, data);

		if (s->flags & 2)
			ccsds_xor_sequence(data, n);

		if (s->flags & 4)
		{
			if (n < 33)
				return;
			r = decode_rs_8(data, NULL, 0, 255 - n);
			if (r < 0)
				return;
			n -= 32;
		}
		deliver_csp_swapped(chan, tag, data, n);
	}
}

/* ---------------- GomSpace AX100 Reed-Solomon mode (GOMX-3) ----------------
 * Whole stream G3RUH-descrambled (x^17+x^12+1), NRZ. 32-bit sync, length
 * byte L (counts itself), RS(255,223) conventional codeword of L-1 bytes. */
#define AX100_SYNC 0x930B51DEULL

static void ax100_symbol(int chan, sat_rx_t *s, int rawbit)
{
	int bit = rawbit ^ ((s->scr >> 11) & 1) ^ ((s->scr >> 16) & 1);

	s->scr = (s->scr << 1) | rawbit;

	if (!s->collecting)
	{
		s->sr = (s->sr << 1) | bit;
		if (popcount64((s->sr ^ AX100_SYNC) & 0xFFFFFFFFULL) <= 4)
		{
			s->collecting = 1;
			s->stage = 0;
			s->have = 0;
			s->need = 8;
		}
		return;
	}

	s->sym[s->have++] = bit ? 255 : 0;
	if (s->have < s->need)
		return;

	if (s->stage == 0)
	{
		unsigned char L;

		pack_hard(s->sym, 8, &L);
		if (L < 34)
		{
			s->collecting = 0;
			return;
		}
		s->len = L - 1;
		s->stage = 1;
		s->have = 0;
		s->need = s->len * 8;
		return;
	}

	s->collecting = 0;
	{
		unsigned char data[256];

		pack_hard(s->sym, s->len * 8, data);
#ifdef HS_SAT_DEBUG
		{
			unsigned char t[256]; int rr;
			memcpy(t, data, s->len);
			rr = decode_rs_8(t, NULL, 0, 255 - s->len);
			fprintf(stderr, "AX100 sync: L=%d rs=%d\n", s->len + 1, rr);
		}
#endif
		if (decode_rs_8(data, NULL, 0, 255 - s->len) >= 0)
			deliver_csp_swapped(chan, "GOMX-3", data, s->len - 32);
	}
}

/* ---------------- LilacSat-2 ----------------
 * The whole bit stream is CCSDS r=1/2 k=7 coded (streaming). In the
 * decoded bits: ASM 1ACFFC1D, then 146 bytes CCSDS-randomized holding
 * RS(146,114) conventional. The 114 data bytes are a KISS byte stream
 * (no command byte) whose packets may span frames; like the original,
 * the packets are unescaped and output one by one (checked against its
 * KISS output, including escapes and a packet spanning two frames).
 *
 * The sync is found in the coded symbols: once the encoder register holds
 * only ASM bits, the code symbols for ASM bits 6..31 are fixed (52
 * symbols). Symbols are kept in the ring s->sym; a frame is decoded from
 * 32 bits before the ASM (Viterbi warm-up) to 32 bits after the frame,
 * so back-to-back frames are all seen. */
#define LS2_DATA 114
#define LS2_CODE 146
#define LS2_PRE_SYMS (2 * (32 + 32))		/* warm-up + ASM, before detection */
#define LS2_POST_SYMS (2 * (LS2_CODE * 8 + 32))
#define LS2_BITS ((LS2_PRE_SYMS + LS2_POST_SYMS) / 2)

static uint64_t ls2_pattern;		/* 52 coded ASM symbols, newest in bit 0 */

typedef struct { unsigned char buf[1024]; int len, esc; } kiss_rx_t;
static kiss_rx_t ls2_kiss[4];

static void ls2_init_pattern(void)
{
	static const unsigned char asm_bytes[4] = { 0x1A, 0xCF, 0xFC, 0x1D };
	unsigned char syms[2 * (32 + 6)];
	int i;

	encode_viterbi27(asm_bytes, 32, syms, CCSDS_POLYS);
	ls2_pattern = 0;
	for (i = 12; i < 64; i++)
		ls2_pattern = (ls2_pattern << 1) | (syms[i] >> 7);
}

static void ls2_kiss_bytes(int chan, const unsigned char *d, int n)
{
	kiss_rx_t *k = &ls2_kiss[chan];
	int i;

	for (i = 0; i < n; i++)
	{
		unsigned char c = d[i];

		if (c == 0xC0)
		{
			deliver(chan, "LilacSat-2", k->buf, k->len);
			k->len = k->esc = 0;
			continue;
		}
		if (k->esc)
		{
			k->esc = 0;
			c = c == 0xDC ? 0xC0 : c == 0xDD ? 0xDB : c;
		}
		else if (c == 0xDB)
		{
			k->esc = 1;
			continue;
		}
		if (k->len < (int)sizeof k->buf)
			k->buf[k->len++] = c;
	}
}

static void ls2_decode(int chan, sat_rx_t *s, unsigned int start)
{
	unsigned char buf[2 * LS2_BITS], out[LS2_BITS / 8];
	unsigned char *data = out + 8;
	int i;

	for (i = 0; i < 2 * LS2_BITS; i++)
		buf[i] = s->sym[(start + i) & (MAX_SYMS - 1)];
	viterbi_decode(buf, LS2_BITS, out, LS2_BITS - 6, CCSDS_POLYS);
	ccsds_xor_sequence(data, LS2_CODE);
	if (decode_rs_8(data, NULL, 0, 255 - LS2_CODE) >= 0)
		ls2_kiss_bytes(chan, data, LS2_DATA);
}

static void lilacsat2_symbol(int chan, sat_rx_t *s, int bit, unsigned char soft)
{
	s->sym[s->cnt & (MAX_SYMS - 1)] = soft;
	s->cnt++;
	s->sr = (s->sr << 1) | bit;

	if (popcount64((s->sr ^ ls2_pattern) & ((1ULL << 52) - 1)) <= 6 && s->npend < 4 &&
		(s->npend == 0 || s->cnt - s->pend[s->npend - 1] > 64))
		s->pend[s->npend++] = s->cnt;

	if (s->npend && s->cnt - s->pend[0] == LS2_POST_SYMS)
	{
		ls2_decode(chan, s, s->pend[0] - LS2_PRE_SYMS);
		s->npend--;
		memmove(s->pend, s->pend + 1, s->npend * sizeof s->pend[0]);
	}
}

/* ---------------- BeeSat-2/4: Mobitex-NX ----------------
 * Sync CCCC0EF0 (bit sync + NX frame sync, the original's [Mobitex] Sync
 * default). Header: control0 control1 FEC callsign(6) callsign-CRC(2),
 * not scrambled; FEC holds the (12,8) parity of control0 (high nibble) and
 * control1. control0 bits 0-4 = blocks - 1. Each block is 240 bits: x^9+x^5+1
 * additive scrambler (reset at the first block, running on), 12x20
 * interleaver, 20 (12,8) codewords = 18 data bytes + CRC-16/X.25 (big-endian).
 *
 * Output, as the original's KISS frames (checked byte-for-byte for 1-4
 * blocks): BE16(18N+20) 04 00 00 00 00 00, then a TUBiX20 master frame:
 * control0 control1 callsign CRC data(18N) AA FF FF FF FF BB. Like the
 * original, a frame is dropped if any block CRC fails; the callsign CRC is
 * not checked and is passed through as received. */
unsigned int hs_mobitex_sync = 0xCCCC0EF0u;	/* [Mobitex] Sync */
#define MBX_HDR_BITS 88
#define MBX_BLK_BITS 240

static const uint16_t MBX_H[4] = { 0xEC8, 0xD34, 0xBA2, 0x751 };	/* parity checks on 12-bit words */

/* Correct up to one error in a 12-bit codeword; returns the data byte or -1. */
static int mbx_decode12(unsigned cw)
{
	unsigned syn = 0, pos;
	int i;

	for (i = 0; i < 4; i++)
		syn |= (unsigned)(popcount64(cw & MBX_H[i]) & 1) << (3 - i);
	if (syn == 0)
		return (int)(cw >> 4);
	for (pos = 0; pos < 12; pos++)
	{
		unsigned e = 0;
		for (i = 0; i < 4; i++)
			e |= (unsigned)(((MBX_H[i] >> pos) & 1)) << (3 - i);
		if (e == syn)
			return (int)((cw ^ (1u << pos)) >> 4);
	}
	return -1;
}

static unsigned crc16_x25(const unsigned char *d, int n)
{
	unsigned c = 0xFFFF;
	int i, j;

	for (i = 0; i < n; i++)
	{
		c ^= d[i];
		for (j = 0; j < 8; j++)
			c = (c & 1) ? (c >> 1) ^ 0x8408 : c >> 1;
	}
	return c ^ 0xFFFF;
}

static void mobitex_frame(int chan, sat_rx_t *s)
{
	unsigned char out[8 + 10 + 32 * 18 + 6];
	unsigned reg = 0x1FF;
	int nblk = s->len, b, n = 0, i;

	out[n++] = (unsigned char)((18 * nblk + 20) >> 8);
	out[n++] = (unsigned char)(18 * nblk + 20);
	out[n++] = 0x04;
	for (i = 0; i < 5; i++)
		out[n++] = 0;
	out[n++] = (unsigned char)(s->flags >> 8);		/* corrected control bytes */
	out[n++] = (unsigned char)s->flags;
	pack_hard(s->sym + 24, 64, out + n);			/* callsign + CRC as received */
	n += 8;

	for (b = 0; b < nblk; b++)
	{
		const unsigned char *bits = s->sym + MBX_HDR_BITS + b * MBX_BLK_BITS;
		unsigned cw[20] = { 0 };
		unsigned char blk[20];
		int c, r;

		for (r = 0; r < 12; r++)
			for (c = 0; c < 20; c++)
			{
				int bit = (bits[20 * r + c] >> 7) ^ (reg & 1);
				reg = (reg >> 1) | ((unsigned)(popcount64(reg & 0x22) & 1) << 9);
				cw[c] |= (unsigned)bit << (11 - r);
			}
		for (c = 0; c < 20; c++)
		{
			int d = mbx_decode12(cw[c]);
			if (d < 0)
				return;
			blk[c] = (unsigned char)d;
		}
		if (crc16_x25(blk, 18) != ((unsigned)blk[18] << 8 | blk[19]))
			return;
		memcpy(out + n, blk, 18);
		n += 18;
	}
	out[n++] = 0xAA;
	for (i = 0; i < 4; i++)
		out[n++] = 0xFF;
	out[n++] = 0xBB;
	deliver(chan, "BeeSat", out, n);
}

static void mobitex_symbol(int chan, sat_rx_t *s, int bit)
{
	if (!s->collecting)
	{
		s->sr = (s->sr << 1) | bit;
		if (popcount64((s->sr ^ hs_mobitex_sync) & 0xFFFFFFFFULL) <= 3)
		{
			s->collecting = 1;
			s->stage = 0;
			s->have = 0;
			s->need = MBX_HDR_BITS;
		}
		return;
	}

	s->sym[s->have++] = bit ? 255 : 0;
	if (s->have < s->need)
		return;

	if (s->stage == 0)
	{
		unsigned char h[3];
		int c0, c1;

		pack_hard(s->sym, 24, h);
		c0 = mbx_decode12((unsigned)h[0] << 4 | h[2] >> 4);
		c1 = mbx_decode12((unsigned)h[1] << 4 | (h[2] & 0x0F));
		if (c0 < 0 || c1 < 0)
		{
			s->collecting = 0;
			return;
		}
		s->flags = c0 << 8 | c1;
		s->len = (c0 & 0x1F) + 1;
		s->stage = 1;
		s->need = MBX_HDR_BITS + s->len * MBX_BLK_BITS;
		return;
	}

	s->collecting = 0;
	mobitex_frame(chan, s);
}

/* ---------------- dispatch ---------------- */

void hs_sat_reset(int chan, int baud)
{
	memset(sat[chan], 0, sizeof sat[chan]);
	memset(&ls2_kiss[chan], 0, sizeof ls2_kiss[chan]);
	if (!ls2_pattern)
		ls2_init_pattern();
	afgmsk_init(chan, baud);
}

void hs_sat_rx_symbol(int chan, float soft)
{
	int pol;
	float v = soft < -1.0f ? -1.0f : soft > 1.0f ? 1.0f : soft;
	unsigned char s8 = (unsigned char)(128.0f + 127.0f * v);
	int hard = soft > 0;

	for (pol = 0; pol < 2; pol++)
	{
		sat_rx_t *s = &sat[chan][pol];
		int bit = hard ^ pol;
		unsigned char sb = pol ? (unsigned char)(255 - s8) : s8;

		switch (hs_framing[chan])
		{
		case HS_FRAMING_AAUSAT4:
			aausat4_symbol(chan, s, bit, sb);
			break;
		case HS_FRAMING_GOMX1:
			u482c_symbol(chan, s, bit, sb, U482C_SYNC, "GOMX-1");
			break;
		case HS_FRAMING_GOMX3:
			ax100_symbol(chan, s, bit);
			break;
		case HS_FRAMING_BEESAT:
			mobitex_symbol(chan, s, bit);
			break;
		case HS_FRAMING_LILACSAT2:
			lilacsat2_symbol(chan, s, bit, sb);
			break;
		default:
			break;
		}
	}
}

/* ---------------- GOMX-1 AF-GMSK front end ----------------
 * MSK on an audio subcarrier: tones at baud/2 ('1') and baud ('0'), so the
 * centre is 0.75*baud (3600 Hz at 4800 bd, 1800 Hz at 2400 bd) - both
 * confirmed against the original. Mix to baseband, low-pass, and take the
 * phase step between samples (FM discriminator), scaled so the deviation
 * (baud/4) gives about +/-8000. */
typedef struct { double ph, w; float k, scale, i1, q1, i2, q2, pi, pq; } afgmsk_t;
static afgmsk_t afg[4];

static void afgmsk_init(int chan, int baud)
{
	afgmsk_t *a = &afg[chan];

	memset(a, 0, sizeof *a);
	a->w = 2.0 * M_PI * 0.75 * baud / 48000.0;
	a->k = (float)(1.0 - exp(-2.0 * M_PI * 0.6 * baud / 48000.0));
	a->scale = (float)(8000.0 / (2.0 * M_PI * (baud / 4.0) / 48000.0));
}

short hs_sat_afgmsk_discriminate(int chan, short sample)
{
	afgmsk_t *a = &afg[chan];
	float i, q, re, im, f;

	i = sample * (float)cos(a->ph);
	q = -sample * (float)sin(a->ph);
	a->ph += a->w;
	if (a->ph > 2.0 * M_PI)
		a->ph -= 2.0 * M_PI;

	a->i1 += a->k * (i - a->i1); a->q1 += a->k * (q - a->q1);
	a->i2 += a->k * (a->i1 - a->i2); a->q2 += a->k * (a->q1 - a->q2);

	/* angle of z[n] * conj(z[n-1]) */
	re = a->i2 * a->pi + a->q2 * a->pq;
	im = a->q2 * a->pi - a->i2 * a->pq;
	a->pi = a->i2; a->pq = a->q2;

	f = (float)atan2(im, re) * a->scale;
	return (short)(f > 32767 ? 32767 : f < -32768 ? -32768 : f);
}
