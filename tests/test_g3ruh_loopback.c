/* G3RUH loopback through the real dw9600.c TX and RX paths at all four
 * HS SoundModem rates (2400/4800/9600/19200), with noise, plus a runtime
 * speed change to check TX timing is recomputed. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "UZ7HOStuff.h"
#include "hs_modes.h"

void init_HS(int snd_ch, int baud, int upsample, int framing);
void dw9600ProcessSample(int snd_ch, short Sample);
void RUHEncode(unsigned char *Data, int Len, int chan);

/* ---- globals normally provided by the rest of the app ---- */
#define ARDOPBufferSize 12000 * 100
short ARDOPTXBuffer[4][ARDOPBufferSize];
int ARDOPTXLen[4], ARDOPTXPtr[4], SampleNo;
unsigned char modem_mode[5];
short rx_baudrate[5], txdelay[5];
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

/* ---- test ---- */
static int failures;
#define CHECK(c, ...) do { printf((c) ? "ok:   " : "FAIL: "); printf(__VA_ARGS__); printf("\n"); if (!(c)) failures++; } while (0)

static unsigned int rng = 1;
static double gauss(void)
{
	double u1, u2;
	rng = rng * 1103515245u + 12345u; u1 = ((rng >> 8) + 1.0) / 16777217.0;
	rng = rng * 1103515245u + 12345u; u2 = ((rng >> 8) + 1.0) / 16777217.0;
	return sqrt(-2 * log(u1)) * cos(2 * 3.14159265358979 * u2);
}

static void clear_rx(int ch)
{
	int i;
	for (i = 0; i < detect_list[ch].Count; i++) freeString(detect_list[ch].Items[i]);
	detect_list[ch].Count = 0;
}

static int frame_received(int ch, const unsigned char *f, int len)
{
	int i;
	for (i = 0; i < detect_list[ch].Count; i++)
		if (detect_list[ch].Items[i]->Length >= len && !memcmp(detect_list[ch].Items[i]->Data, f, len)) return 1;
	return 0;
}

/* Transmit one frame on ch (already initialised for tx), receive it on rx_ch. */
static int loop(int ch, int rx_ch, int baud, double noise_rms, int *nsamp)
{
	unsigned char frame[64];
	int i, n, ok;
	const char hdr[] = "\x82\xa0\xa4\xa6\x40\x40\x60\x9c\x60\x86\x82\x98\x98\x61\x03\xf0";

	memcpy(frame, hdr, 16);
	for (i = 16; i < 56; i++) frame[i] = (unsigned char)(rand() & 0xff);

	RUHEncode(frame, 56, ch);
	n = ARDOPTXLen[ch];
	*nsamp = n;
	clear_rx(rx_ch);

	for (i = 0; i < 4800; i++) dw9600ProcessSample(rx_ch, (short)(noise_rms * gauss()));
	for (i = 0; i < n; i++)
	{
		double s = 0.5 * ARDOPTXBuffer[ch][i] + noise_rms * gauss();
		dw9600ProcessSample(rx_ch, (short)(s > 32767 ? 32767 : s < -32768 ? -32768 : s));
	}
	for (i = 0; i < 4800; i++) dw9600ProcessSample(rx_ch, (short)(noise_rms * gauss()));

	ok = frame_received(rx_ch, frame, 56);
	(void)baud;
	return ok;
}

int main(void)
{
	static const struct { int speed, baud; } rates[] = {
		{ SPEED_RUH24, 2400 }, { SPEED_RUH48, 4800 }, { SPEED_RUH96, 9600 }, { SPEED_RUH192, 19200 } };
	int r, n, expect;

	for (r = 0; r < 4; r++)
	{
		const hs_mode_t *m = hs_mode_for_speed(rates[r].speed);
		int ch = 0;

		txdelay[ch] = tx_baudrate[ch] = 0;
		init_HS(ch, m->baud, m->upsample, m->framing);
		tx_baudrate[ch] = m->baud;
		txdelay[ch] = 50;

		CHECK(loop(ch, ch, m->baud, 1500.0, &n), "%s: frame decoded with noise", m->name);
		/* 50 ms txdelay flags + 56+2 bytes + flag (+ <= 20%% bit stuffing) */
		expect = (int)((m->baud * 0.050 / 8 + 59) * 8 * 48000.0 / m->baud);
		CHECK(n >= expect && n <= expect * 1.25, "%s: TX length %d samples (expected ~%d)", m->name, n, expect);
	}

	/* Runtime speed change on channel B: 2400 -> 9600. Upstream kept the
	 * 2400 bd TX timing; the frame must decode with a 9600 bd receiver. */
	init_HS(1, 2400, 1, HS_FRAMING_G3RUH);
	init_HS(1, 9600, 1, HS_FRAMING_G3RUH);
	tx_baudrate[1] = 9600; txdelay[1] = 50;
	CHECK(loop(1, 1, 9600, 1000.0, &n), "channel B 2400->9600 switch: TX uses new bit rate");

	/* Negative control: the checks above must be able to fail. A 9600 bd
	 * frame from channel B must NOT decode on a 4800 bd receiver. */
	init_HS(2, 4800, 1, HS_FRAMING_G3RUH);
	CHECK(!loop(1, 2, 9600, 1000.0, &n), "negative control: 9600 bd TX not decoded by 4800 bd RX");

	/* Channel D (upstream had no TX timing for C/D). */
	init_HS(3, 4800, 1, HS_FRAMING_G3RUH);
	tx_baudrate[3] = 4800; txdelay[3] = 50;
	CHECK(loop(3, 3, 4800, 1000.0, &n), "channel D at 4800: TX/RX work");

	printf("%s (%d failures)\n", failures ? "FAILED" : "PASSED", failures);
	return failures != 0;
}
