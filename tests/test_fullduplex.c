/* Full-duplex tests against the real modem core (SMMain.c, sm_main.c,
 * ax25_demod.c, dw9600.c):
 *  1. Full-duplex channel keeps receiving while TX is active, while a
 *     half-duplex channel stays muted during TX.
 *  2. Both channels receive normally when idle.
 *  3. Full-duplex channel starts TX immediately even while DCD is asserted,
 *     while a half-duplex channel waits for DCD to clear.
 *  4. Repeated RX ticks during an active full-duplex TX do not re-emit
 *     KISS TX monitor frames for already-queued TX frames.
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "UZ7HOStuff.h"
#include "hs_modes.h"
#include "resample.h"

/* Declarations for real modem core entry points */
extern void ProcessNewSamples(short *Samples, int nSamples);
extern void chk_dcd1(int snd_ch, int buf_size);
extern void init_speed(int snd_ch);
extern int RUHEncode(unsigned char *Data, int Len, int Chan);
extern void KISS_init(void);
extern unsigned short get_fcs(unsigned char *data, unsigned short len);
extern TStringList detect_list[5];
extern TStringList detect_list_c[5];
extern float resptime_tick[5];
extern int dcd_on_hdr[5];
extern int blnBusyStatus;

/* ---------- Minimal host/platform stubs for smp_core ---------- */
int SoundMode = 0;
int UDPServ = 0;
int using48000 = 1;
int SampleRate = 48000;
int SendSize = 4096;
int txLatency = 0;
int useTimedPTT = 0;
int RSID_UI[4] = { 0 };
int RSID_SABM[4] = { 0 };
int RSID_SetModem[4] = { 0 };
static short dummy_dma[4096 * 2];
short *DMABuffer = dummy_dma;

static int rx_frames[4];
static int tx_frames[4];
static int kiss_server_msgs;

void put_frame(int snd_ch, string *frame, char *code, int tx_stat, int excluded)
{
	(void)frame; (void)code; (void)excluded;
	if (snd_ch >= 0 && snd_ch < 4)
	{
		if (tx_stat) tx_frames[snd_ch]++;
		else rx_frames[snd_ch]++;
	}
}

void KISSSendtoServer(void *sock, Byte *Msg, int Len)
{
	(void)sock; (void)Len;
	kiss_server_msgs++;
	free(Msg);
}

void Debugprintf(const char *format, ...) { (void)format; }
void updateDCD(int Chan, int State) { (void)Chan; (void)State; }
void UpdatePTTStats(int Chan, int State) { (void)Chan; (void)State; }
void SendMgmtPTT(int Chan, int State) { (void)Chan; (void)State; }
void StartWatchdog(void) {}
void StopWatchdog(void) {}
void startpttOnTimer(void) {}
void checkforCWID(void) {}
void doWaterfall(int chan) { (void)chan; }
void displayWaterfall(void) {}
void init_raduga(void) {}
void CheckPSKWindows(void) {}
void SMUpdatePhaseConstellation(int chan, short *x, short *y, int n) { (void)chan; (void)x; (void)y; (void)n; }
void mon_rsid(int chan, char *msg) { (void)chan; (void)msg; }
void sendSamplestoUDP(short *Samples, int nSamples, int Port) { (void)Samples; (void)nSamples; (void)Port; }
void UDPPollReceivedSamples(void) {}
void PollQSound(void) {}
void PollReceivedSamples(void) {}
void SoundFlush(void) { SoundIsPlaying = FALSE; }
short *SoundInit(void) { return dummy_dma; }
short *SendtoCard(short *buf, int n) { (void)n; return buf ? buf : dummy_dma; }
void platformInit(void) {}
void printtick(char *msg) { (void)msg; }
void openTraceLog(void) {}
void closeTraceLog(void) {}
void writeTraceLog(char *msg) { (void)msg; }
void debugTimeStamp(void) {}
unsigned int getTicks(void) { return 0; }
int OpenCOMPort(void *p, int s, int a, int b, int c, int d) { (void)p;(void)s;(void)a;(void)b;(void)c;(void)d; return 0; }
void CloseCOMPort(int fd) { (void)fd; }
void WriteCOMBlock(int fd, unsigned char *b, int n) { (void)fd; (void)b; (void)n; }
void COMSetRTS(int fd) { (void)fd; }
void COMClearRTS(int fd) { (void)fd; }
void COMSetDTR(int fd) { (void)fd; }
void COMClearDTR(int fd) { (void)fd; }
void HAMLIBSetPTT(int s) { (void)s; }
void FLRigSetPTT(int s) { (void)s; }
void RHPLinkConnected(TAX25Port *p, int ch) { (void)p; (void)ch; }
void RHPLinkClosed(TAX25Port *p, int ch) { (void)p; (void)ch; }
int RHPLinkRXED(TAX25Port *p, int ch, unsigned char *d, string *s) { (void)p;(void)ch;(void)d;(void)s; return 0; }

#ifdef WIN32
/* Match LARGE_INTEGER globals referenced by ARDOPC.c on WIN32 without
 * pulling <windows.h> after UZ7HOStuff.h's BOOL/UCHAR/UINT macros. */
long long Frequency;
long long StartTicks;
long long NewTicks;
#else
int stricmp(const char *a, const char *b) { return strcasecmp(a, b); }
#endif

/* ---------- Helpers ---------- */
static int failures;
#define CHECK(c, ...) do { printf((c) ? "ok:   " : "FAIL: "); printf(__VA_ARGS__); printf("\n"); if (!(c)) failures++; } while (0)

static int build_ax25_ui(unsigned char *out, const char *src, const char *dst, const char *payload)
{
	int i, n = 0;
	const char *calls[2] = { dst, src };
	for (int c = 0; c < 2; c++)
	{
		for (i = 0; i < 6; i++)
		{
			char ch = calls[c][i] ? calls[c][i] : ' ';
			if (i > 0 && calls[c][i - 1] == 0) ch = ' ';
			out[n++] = (unsigned char)(ch << 1);
		}
		out[n++] = (c == 1) ? 0x61 : 0x60;
	}
	out[n++] = 0x03;
	out[n++] = 0xF0;
	while (*payload)
		out[n++] = (unsigned char)*payload++;
	return n;
}

static void feed_stereo_waveform(const short *mono, int total_samples)
{
	static short chunk[2048 * 2];
	int pos = 0;
	int pad = 2048 * 4;
	int total = total_samples + pad;

	while (pos < total)
	{
		int i;
		for (i = 0; i < 2048; i++)
		{
			short s = (pos + i < total_samples) ? mono[pos + i] : 0;
			chunk[2 * i] = s;
			chunk[2 * i + 1] = s;
		}
		ProcessNewSamples(chunk, 2048);
		pos += 2048;
	}
}

static string *make_kiss_queued_frame(const unsigned char *ax25, int len)
{
	string *s = newString();
	unsigned char ctl = 0;
	unsigned short fcs = get_fcs((unsigned char *)ax25, (unsigned short)len);
	unsigned char crc[2] = { (unsigned char)(fcs & 0xFF), (unsigned char)(fcs >> 8) };
	stringAdd(s, &ctl, 1);
	stringAdd(s, (unsigned char *)ax25, len);
	stringAdd(s, crc, 2);
	return s;
}

int main(void)
{
	unsigned char ax25[128];
	int ax25_len;
	short *mono_copy;
	int mono_len;

	/* Configure two 48 kHz G3RUH 9600 channels:
	 *  - ch 0 (Left):  FullDuplex = 1
	 *  - ch 1 (Right): FullDuplex = 0 */
	using48000 = 1;
	SampleRate = 48000;
	RX_Samplerate = 48000;
	TX_Samplerate = 48000;
	rx_bufsize = 512;
	SendSize = 4096;

	UsingLeft = 1;
	UsingRight = 1;
	UsingBothChannels = 1;

	soundChannel[0] = LEFT;
	soundChannel[1] = RIGHT;
	soundChannel[2] = 0;
	soundChannel[3] = 0;
	modemtoSoundLR[0] = 0;
	modemtoSoundLR[1] = 1;

	speed[0] = SPEED_RUH96;
	speed[1] = SPEED_RUH96;
	fullduplex[0] = 1;
	fullduplex[1] = 0;

	txdelay[0] = txdelay[1] = 100;
	txtail[0] = txtail[1] = 50;
	slottime[0] = slottime[1] = 100;
	persist[0] = persist[1] = 128;
	resptime[0] = resptime[1] = 1500;
	KISSServ = 1;
	AGWServ = 0;

	KISS_init();
	for (int ch = 0; ch < 4; ch++)
	{
		initTStringList(&all_frame_buf[ch]);
		initTStringList(&detect_list[ch]);
		initTStringList(&detect_list_c[ch]);
		initTStringList(&KISS_acked[ch]);
	}
	init_speed(0);
	init_speed(1);
	rs_reset();

	/* Generate a valid G3RUH 9600 frame waveform */
	ax25_len = build_ax25_ui(ax25, "N0CALL", "APRS", "FULL DUPLEX TEST FRAME");
	RUHEncode(ax25, ax25_len, 0);
	mono_len = ARDOPTXLen[0];
	CHECK(mono_len > 2000, "encoded G3RUH 9600 waveform (%d samples)", mono_len);
	mono_copy = (short *)malloc((size_t)mono_len * sizeof(short));
	memcpy(mono_copy, ARDOPTXBuffer[0], (size_t)mono_len * sizeof(short));

	/* 1. During active TX: full-duplex ch 0 receives, half-duplex ch 1 stays muted */
	memset(rx_frames, 0, sizeof(rx_frames));
	SoundIsPlaying = TRUE;
	snd_status[0] = SND_TX;
	snd_status[1] = SND_IDLE;
	feed_stereo_waveform(mono_copy, mono_len);
	CHECK(rx_frames[0] == 1, "ch 0 (FullDuplex=1) decoded during TX (got %d)", rx_frames[0]);
	CHECK(rx_frames[1] == 0, "ch 1 (FullDuplex=0) muted during TX (got %d)", rx_frames[1]);

	/* 2. When idle: both channels decode normally */
	memset(rx_frames, 0, sizeof(rx_frames));
	SoundIsPlaying = FALSE;
	snd_status[0] = SND_IDLE;
	snd_status[1] = SND_IDLE;
	feed_stereo_waveform(mono_copy, mono_len);
	CHECK(rx_frames[0] == 1 && rx_frames[1] == 1,
		"both channels decode when idle (ch0=%d, ch1=%d)", rx_frames[0], rx_frames[1]);

	/* 3. Under continuous DCD: half-duplex holds off, full-duplex transmits immediately */
	blnBusyStatus = 1;
	dcd_on_hdr[0] = 1;
	dcd_on_hdr[1] = 1;
	resptime_tick[0] = 0;
	resptime_tick[1] = 0;
	SoundIsPlaying = FALSE;
	snd_status[0] = SND_IDLE;
	snd_status[1] = SND_IDLE;
	tx_status[0] = TX_SILENCE;
	tx_status[1] = TX_SILENCE;
	DMABuffer = dummy_dma;

	Add(&KISS.buffer[1], make_kiss_queued_frame(ax25, ax25_len));
	for (int i = 0; i < 50; i++)
		chk_dcd1(1, 512);
	CHECK(snd_status[1] == SND_IDLE && !SoundIsPlaying && KISS.buffer[1].Count == 1,
		"ch 1 (FullDuplex=0) holds off TX while DCD is active");
	Clear(&KISS.buffer[1]);

	Add(&KISS.buffer[0], make_kiss_queued_frame(ax25, ax25_len));
	chk_dcd1(0, 512);
	CHECK(snd_status[0] == SND_TX && SoundIsPlaying && KISS.buffer[0].Count == 0,
		"ch 0 (FullDuplex=1) starts TX immediately while DCD is active");

	/* 4. Repeated chk_dcd1 calls during active TX do not duplicate KISS TX monitor */
	Add(&all_frame_buf[0], make_kiss_queued_frame(ax25, ax25_len));
	kiss_server_msgs = 0;
	for (int i = 0; i < 10; i++)
		chk_dcd1(0, 512);
	CHECK(kiss_server_msgs == 0,
		"no duplicate KISS TX monitor frames emitted during active full-duplex TX (got %d)",
		kiss_server_msgs);

	free(mono_copy);
	printf("%s (%d failures)\n", failures ? "FAILED" : "PASSED", failures);
	return failures != 0;
}
