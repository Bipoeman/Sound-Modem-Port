/* Portable subset of Phil Karn's libfec (KA9Q), LGPL-2.1.
 * Replaces the original fec.h, which used x86 inline assembly and
 * SIMD dispatch. Only the portable C implementations are built.
 *
 * Provides the functionality of the fec.dll shipped with UZ7HO
 * High-Speed SoundModem: K=7 r=1/2 Viterbi, Reed-Solomon (generic and
 * CCSDS 255,223 dual-basis) and the CCSDS pseudo-random sequence.
 */
#ifndef SMP_FEC_H
#define SMP_FEC_H

#ifdef __cplusplus
extern "C" {
#endif

/* r=1/2 k=7 convolutional code polynomials.
 * NASA-DSN convention: V27POLYA inverted, then V27POLYB.
 * CCSDS/NASA-GSFC convention: V27POLYB, then V27POLYA inverted. */
#define V27POLYA 0x6d
#define V27POLYB 0x4f

/* Parity of a value: 1 = odd, 0 = even */
extern const unsigned char Partab[256];
static inline int parityb(unsigned char x) { return Partab[x]; }
static inline int parity(int x)
{
	x ^= (x >> 16);
	x ^= (x >> 8);
	return parityb((unsigned char)x);
}

/* K=7 r=1/2 Viterbi decoder (portable C) */
void *create_viterbi27_port(int len);
void set_viterbi27_polynomial_port(int polys[2]);
int init_viterbi27_port(void *vp, int starting_state);
int update_viterbi27_blk_port(void *vp, unsigned char sym[], int npairs);
int chainback_viterbi27_port(void *vp, unsigned char *data, unsigned int nbits, unsigned int endstate);
void delete_viterbi27_port(void *vp);

/* K=7 r=1/2 convolutional encoder (matches the decoder above).
 * Encodes nbits data bits (MSB first) followed by 6 zero tail bits.
 * Output: one symbol per byte, 0 or 255, 2*(nbits+6) symbols.
 * polys may be NULL for the default {V27POLYA, V27POLYB}; a negative
 * polynomial inverts that output, as in the decoder. Returns symbol count. */
int encode_viterbi27(const unsigned char *data, int nbits, unsigned char *syms, const int polys[2]);

/* Generic Reed-Solomon over GF(2^m), m <= 8 */
void *init_rs_char(int symsize, int gfpoly, int fcr, int prim, int nroots, int pad);
void free_rs_char(void *rs);
void encode_rs_char(void *rs, unsigned char *data, unsigned char *parity);
int decode_rs_char(void *rs, unsigned char *data, int *eras_pos, int no_eras);

/* CCSDS RS(255,223), dual-basis representation (as used by CCSDS
 * satellite links). pad = number of leading zero (virtual) symbols for
 * shortened codes; the data block is 223-pad bytes. */
void encode_rs_ccsds(const unsigned char *data, unsigned char *parity, int pad);
int decode_rs_ccsds(unsigned char *data, int *eras_pos, int no_eras, int pad);

/* RS(255,223) with the CCSDS field and generator but conventional basis
 * (libfec encode_rs_8/decode_rs_8), as used by AAUSAT-4, GomSpace
 * U482C/AX100 and LilacSat-2. Same pad/shortening rules as above. */
void encode_rs_8(const unsigned char *data, unsigned char *parity, int pad);
int decode_rs_8(unsigned char *data, int *eras_pos, int no_eras, int pad);

/* CCSDS pseudo-randomizer, h(x) = x^8+x^7+x^5+x^3+1, seed 0xFF.
 * ccsds_generate_sequence fills len bytes of the PN sequence;
 * ccsds_xor_sequence XORs it over buf (randomize == derandomize). */
void ccsds_generate_sequence(unsigned char *seq, int len);
void ccsds_xor_sequence(unsigned char *buf, int len);

#ifdef __cplusplus
}
#endif

#endif
