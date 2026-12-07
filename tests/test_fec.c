/* FEC subset tests: Viterbi K=7 r=1/2, CCSDS RS(255,223), CCSDS PN. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fec.h"

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL: %s\n", msg); failures++; } else printf("ok:   %s\n", msg); } while (0)

static unsigned int rng = 12345;
static unsigned int rnd(void) { rng = rng * 1103515245u + 12345u; return (rng >> 16) & 0x7FFF; }

static void test_viterbi(void)
{
	enum { NBYTES = 64, NBITS = NBYTES * 8 };
	unsigned char data[NBYTES], out[NBYTES], syms[2 * (NBITS + 6)];
	void *vp;
	int i, n, flips;

	for (i = 0; i < NBYTES; i++) data[i] = (unsigned char)rnd();
	n = encode_viterbi27(data, NBITS, syms, NULL);
	CHECK(n == 2 * (NBITS + 6), "viterbi encoder symbol count");

	/* Clean channel */
	vp = create_viterbi27_port(NBITS);
	init_viterbi27_port(vp, 0);
	update_viterbi27_blk_port(vp, syms, NBITS + 6);
	chainback_viterbi27_port(vp, out, NBITS, 0);
	CHECK(memcmp(data, out, NBYTES) == 0, "viterbi decodes clean channel");

	/* Scattered hard symbol errors, well within free distance (10) */
	for (i = 0, flips = 0; i < n; i += 37, flips++) syms[i] ^= 0xFF;
	init_viterbi27_port(vp, 0);
	update_viterbi27_blk_port(vp, syms, NBITS + 6);
	chainback_viterbi27_port(vp, out, NBITS, 0);
	CHECK(memcmp(data, out, NBYTES) == 0, "viterbi corrects scattered symbol errors");
	printf("      (%d of %d symbols flipped)\n", flips, n);
	delete_viterbi27_port(vp);
}

static void test_rs_ccsds(int pad)
{
	unsigned char block[255], orig[255];
	int k = 223 - pad, len = 255 - pad, i, r;
	char msg[96];

	for (i = 0; i < k; i++) block[i] = (unsigned char)rnd();
	encode_rs_ccsds(block, block + k, pad);
	memcpy(orig, block, len);

	r = decode_rs_ccsds(block, NULL, 0, pad);
	snprintf(msg, sizeof msg, "RS ccsds pad=%d: clean block, 0 corrections", pad);
	CHECK(r == 0 && memcmp(block, orig, len) == 0, msg);

	for (i = 0; i < 16; i++) block[(i * 13) % len] ^= (unsigned char)(1 + rnd() % 255);
	r = decode_rs_ccsds(block, NULL, 0, pad);
	snprintf(msg, sizeof msg, "RS ccsds pad=%d: corrects 16 byte errors (r=%d)", pad, r);
	CHECK(r == 16 && memcmp(block, orig, len) == 0, msg);
}

static void test_rs_conventional(int pad)
{
	unsigned char block[255], orig[255];
	int k = 223 - pad, len = 255 - pad, i, r;
	char msg[96];

	for (i = 0; i < k; i++) block[i] = (unsigned char)rnd();
	encode_rs_8(block, block + k, pad);
	memcpy(orig, block, len);
	for (i = 0; i < 16; i++) block[(i * 7) % len] ^= (unsigned char)(1 + rnd() % 255);
	r = decode_rs_8(block, NULL, 0, pad);
	snprintf(msg, sizeof msg, "RS conventional pad=%d: corrects 16 byte errors (r=%d)", pad, r);
	CHECK(r == 16 && memcmp(block, orig, len) == 0, msg);

	/* Must differ from the dual-basis code: a dual-basis codeword is not
	 * a valid conventional one. */
	for (i = 0; i < k; i++) block[i] = orig[i];
	encode_rs_ccsds(block, block + k, pad);
	CHECK(memcmp(block + k, orig + k, 32) != 0, "conventional and dual-basis parity differ");
}

static void test_pn(void)
{
	static const unsigned char want[16] = { 0xFF, 0x48, 0x0E, 0xC0, 0x9A, 0x0D, 0x70, 0xBC,
	                                        0x8E, 0x2C, 0x93, 0xAD, 0xA7, 0xB7, 0x46, 0xCE };
	unsigned char seq[16], buf[300], copy[300];
	int i;

	ccsds_generate_sequence(seq, 16);
	CHECK(memcmp(seq, want, 16) == 0, "CCSDS PN matches standard first 16 bytes");

	for (i = 0; i < 300; i++) buf[i] = (unsigned char)rnd();
	memcpy(copy, buf, 300);
	ccsds_xor_sequence(buf, 300);
	CHECK(memcmp(buf, copy, 300) != 0, "CCSDS randomizer changes data");
	ccsds_xor_sequence(buf, 300);
	CHECK(memcmp(buf, copy, 300) == 0, "CCSDS randomizer is self-inverse");
}

int main(void)
{
	test_viterbi();
	test_rs_ccsds(0);
	test_rs_ccsds(128);
	test_rs_conventional(0);
	test_rs_conventional(131);
	test_pn();
	printf("%s (%d failures)\n", failures ? "FAILED" : "PASSED", failures);
	return failures ? 1 : 0;
}
