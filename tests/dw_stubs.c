/* Minimal stand-ins for the QtSoundModem globals and helpers that
 * dw9600.c needs, so its modulator/demodulator can run in tests/tools. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "UZ7HOStuff.h"
#include "dw_stubs.h"

/* ---- globals normally provided by the rest of the app ---- */
short ARDOPTXBuffer[4][ARDOPBufferSize];
int ARDOPTXLen[4], ARDOPTXPtr[4], SampleNo;
unsigned char modem_mode[5];
short rx_baudrate[5], txdelay[5], txtail[5];
unsigned short tx_baudrate[5], tx_bitrate[5];
int il2p_mode[4];
TStringList detect_list[5], detect_list_c[5];
struct TDetector_t DET[nr_emph + 1][16];

void Debugprintf(const char *f, ...) { (void)f; }
typedef struct { int rec, mark, space; } alevel_stub_t;
alevel_stub_t demod_get_audio_level(int c, int s) { alevel_stub_t a = { 50, -1, -1 }; (void)c; (void)s; return a; }
void il2p_rec_bit(int c, int s, int sl, int d) { (void)c; (void)s; (void)sl; (void)d; }
string *il2p_send_frame(int c, void *pp, int m, int p) { (void)c; (void)pp; (void)m; (void)p; return NULL; }
void *ax25_new(void) { return NULL; }
void ax25_delete(void *p) { (void)p; }

string *newString(void) { string *s = calloc(1, sizeof *s); s->Data = malloc(1024); s->AllocatedLength = 1024; return s; }
void freeString(string *s) { free(s->Data); free(s); }
string *mystringAdd(string *s, unsigned char *c, int n, const char *f, int l)
{
	(void)f; (void)l;
	if (s->Length + n > s->AllocatedLength) { s->AllocatedLength = s->Length + n + 256; s->Data = realloc(s->Data, s->AllocatedLength); }
	memcpy(s->Data + s->Length, c, n); s->Length += n; return s;
}
int Add(TStringList *L, string *s) { L->Items = realloc(L->Items, (L->Count + 1) * sizeof *L->Items); L->Items[L->Count++] = s; return L->Count; }
int my_indexof(TStringList *L, string *s)
{
	int i;
	for (i = 0; i < L->Count; i++)
		if (L->Items[i]->Length == s->Length && !memcmp(L->Items[i]->Data, s->Data, s->Length)) return i;
	return -1;
}
/* AX.25 FCS: CRC-16/X.25 */
unsigned short get_fcs(unsigned char *d, unsigned short len)
{
	unsigned short crc = 0xFFFF; int i, b;
	for (i = 0; i < len; i++) { crc ^= d[i]; for (b = 0; b < 8; b++) crc = (crc & 1) ? (crc >> 1) ^ 0x8408 : crc >> 1; }
	return crc ^ 0xFFFF;
}

#ifdef _MSC_VER
/* dw9600.h calls __builtin_popcount; the main app gets this from il2p.c. */
int __builtin_popcount(unsigned int n)
{
	int c = 0;
	while (n) { c += (int)(n & 1u); n >>= 1; }
	return c;
}
#endif

