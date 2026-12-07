/* Standard SoundModem 1.14 mode loopback (12 kHz AFSK/BPSK/QPSK),
 * mixed-mode 48 kHz (AFSK 1200 + G3RUH 9600), and AGWPE host interface
 * tests against the real modem core (smp_core).
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "UZ7HOStuff.h"
#include "hs_modes.h"
#include "resample.h"

extern void RsCreate(void);
extern void detector_init(void);
extern void KISS_init(void);
extern void ax25_init(void);
extern void il2p_init(int fx25);
extern void ProcessNewSamples(short *Samples, int nSamples);
extern void DoTX(int Chan);
extern void set_speed(int snd_ch, int Modem);
extern void init_speed(int snd_ch);
extern void AGW_add_socket(void *socket);
extern void AGW_del_socket(void *socket);
extern void AGW_explode_frame(void *socket, UCHAR *data, int length);
extern unsigned short get_fcs(unsigned char *data, unsigned short len);
extern int Number;
extern int nonGUIMode;

/* ---------- Host/platform stubs for smp_core ---------- */
int SoundMode = 0;
int UDPServ = 0;
int using48000 = 0;
int SampleRate = 12000;
int SendSize = 1024;
int txLatency = 0;
int useTimedPTT = 0;
int RSID_UI[4] = { 0 };
int RSID_SABM[4] = { 0 };
int RSID_SetModem[4] = { 0 };

/* Capture stereo TX samples emitted by SendtoCard */
#define MAX_CAP_FRAMES 200000
static short cap_stereo[MAX_CAP_FRAMES * 2];
static int cap_frames = 0;
static short dma_buf[4096 * 2];
short *DMABuffer = dma_buf;

static int rx_count[4];
static unsigned char last_rx_data[4][512];
static int last_rx_len[4];

/* Capture AGW frames sent back to our test client via KISSSendtoServer */
static int agw_got_R = 0;
static int agw_got_G = 0;
static int agw_got_K = 0;
static char agw_port_info[512];
static unsigned char agw_last_K[512];
static int agw_last_K_len = 0;
static int fake_client_sentinel = 1;
static void *TEST_AGW_SOCK = &fake_client_sentinel;

void put_frame(int snd_ch, string *frame, char *code, int tx_stat, int excluded)
{
	(void)code; (void)excluded;
	if (!tx_stat && snd_ch >= 0 && snd_ch < 4 && frame && frame->Length > 0)
	{
		int n = frame->Length < 512 ? frame->Length : 512;
		memcpy(last_rx_data[snd_ch], frame->Data, (size_t)n);
		last_rx_len[snd_ch] = n;
		rx_count[snd_ch]++;
	}
}

void KISSSendtoServer(void *sock, Byte *Msg, int Len)
{
	if (sock == TEST_AGW_SOCK && Len >= 36)
	{
		unsigned char kind = Msg[4];
		unsigned int dlen = (unsigned int)Msg[28] |
		                    ((unsigned int)Msg[29] << 8) |
		                    ((unsigned int)Msg[30] << 16) |
		                    ((unsigned int)Msg[31] << 24);
		if (kind == 'R' && dlen >= 8)
			agw_got_R++;
		else if (kind == 'G' && dlen > 0)
		{
			int n = (int)dlen < 511 ? (int)dlen : 511;
			memcpy(agw_port_info, Msg + 36, (size_t)n);
			agw_port_info[n] = '\0';
			agw_got_G++;
		}
		else if (kind == 'K' && dlen > 0)
		{
			int n = (int)dlen < 512 ? (int)dlen : 512;
			memcpy(agw_last_K, Msg + 36, (size_t)n);
			agw_last_K_len = n;
			agw_got_K++;
		}
	}
	free(Msg);
}

short *SoundInit(void) { return dma_buf; }

short *SendtoCard(short *buf, int n)
{
	if (buf && n > 0 && cap_frames + n <= MAX_CAP_FRAMES)
	{
		memcpy(&cap_stereo[cap_frames * 2], buf, (size_t)n * 2 * sizeof(short));
		cap_frames += n;
	}
	return dma_buf;
}

void SoundFlush(void)
{
	if (Number > 0)
	{
		SendtoCard(dma_buf, Number);
		Number = 0;
	}
	SoundIsPlaying = FALSE;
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
void SMUpdatePhaseConstellation(int chan, short *x, short *y, int n) { (void)chan;(void)x;(void)y;(void)n; }
void mon_rsid(int chan, char *msg) { (void)chan;(void)msg; }
void sendSamplestoUDP(short *Samples, int nSamples, int Port) { (void)Samples;(void)nSamples;(void)Port; }
void UDPPollReceivedSamples(void) {}
void PollQSound(void) {}
void PollReceivedSamples(void) {}
void platformInit(void) {}
void printtick(char *msg) { (void)msg; }
void openTraceLog(void) {}
void closeTraceLog(void) {}
void writeTraceLog(char *msg) { (void)msg; }
void debugTimeStamp(void) {}
unsigned int getTicks(void) { return 0; }
int OpenCOMPort(void *p, int s, int a, int b, int c, int d) { (void)p;(void)s;(void)a;(void)b;(void)c;(void)d; return 0; }
void CloseCOMPort(int fd) { (void)fd; }
void WriteCOMBlock(int fd, unsigned char *b, int n) { (void)fd;(void)b;(void)n; }
void COMSetRTS(int fd) { (void)fd; }
void COMClearRTS(int fd) { (void)fd; }
void COMSetDTR(int fd) { (void)fd; }
void COMClearDTR(int fd) { (void)fd; }
void HAMLIBSetPTT(int s) { (void)s; }
void FLRigSetPTT(int s) { (void)s; }
void RHPLinkConnected(TAX25Port *p, int ch) { (void)p;(void)ch; }
void RHPLinkClosed(TAX25Port *p, int ch) { (void)p;(void)ch; }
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

static void queue_tx_frame(int ch, const unsigned char *ax25, int len)
{
	string *s = newString();
	unsigned char ctl = 0;
	unsigned short fcs = get_fcs((unsigned char *)ax25, (unsigned short)len);
	unsigned char crc[2] = { (unsigned char)(fcs & 0xFF), (unsigned char)(fcs >> 8) };
	stringAdd(s, &ctl, 1);
	stringAdd(s, (unsigned char *)ax25, len);
	stringAdd(s, crc, 2);
	Add(&all_frame_buf[ch], s);
}

static void run_tx_to_completion(int ch)
{
	int guard = 0;
	cap_frames = 0;
	Number = 0;
	DMABuffer = dma_buf;
	SoundIsPlaying = FALSE;
	snd_status[ch] = SND_IDLE;
	tx_status[ch] = TX_SILENCE;

	DoTX(ch);
	while ((tx_status[ch] != TX_SILENCE || SoundIsPlaying) && guard++ < 500)
		DoTX(ch);
}

static void feed_captured_rx(int chunk_size)
{
	static short chunk[2048 * 2];
	int pad = chunk_size * 6;
	int total = cap_frames + pad;
	int pos = 0;

	SoundIsPlaying = FALSE;
	snd_status[0] = snd_status[1] = SND_IDLE;
	while (pos < total)
	{
		for (int i = 0; i < chunk_size; i++)
		{
			if (pos + i < cap_frames)
			{
				chunk[2 * i] = cap_stereo[(pos + i) * 2];
				chunk[2 * i + 1] = cap_stereo[(pos + i) * 2 + 1];
			}
			else
			{
				chunk[2 * i] = 0;
				chunk[2 * i + 1] = 0;
			}
		}
		ProcessNewSamples(chunk, chunk_size);
		pos += chunk_size;
	}
}

static void make_agw_hdr(unsigned char *hdr, int port, char kind, unsigned int dlen)
{
	memset(hdr, 0, 36);
	hdr[0] = (unsigned char)port;
	hdr[4] = (unsigned char)kind;
	hdr[28] = (unsigned char)(dlen & 0xFF);
	hdr[29] = (unsigned char)((dlen >> 8) & 0xFF);
	hdr[30] = (unsigned char)((dlen >> 16) & 0xFF);
	hdr[31] = (unsigned char)((dlen >> 24) & 0xFF);
}

static int test_std_mode(int mode_id, const char *label)
{
	unsigned char ax25[128];
	int len = build_ax25_ui(ax25, "N0STD", "TEST", label);

	using48000 = 0;
	SampleRate = 12000;
	RX_Samplerate = 12000;
	TX_Samplerate = 12000;
	SendSize = 1024;
	rx_bufsize = 512;
	tx_bufsize = 512;
	UsingLeft = 1;
	UsingRight = 0;
	UsingBothChannels = 0;
	soundChannel[0] = LEFT;
	soundChannel[1] = soundChannel[2] = soundChannel[3] = 0;
	modemtoSoundLR[0] = 0;
	rx_freq[0] = tx_freq[0] = 1700;
	txdelay[0] = 250;
	txtail[0] = 50;
	RCVR[0] = 0;
	emph_all[0] = 0;
	emph_db[0] = 0;
	fx25_mode[0] = 0;
	il2p_mode[0] = 0;

	set_speed(0, mode_id);
	rx_count[0] = 0;
	last_rx_len[0] = 0;

	queue_tx_frame(0, ax25, len);
	run_tx_to_completion(0);
	feed_captured_rx(512);

	int matched = (rx_count[0] >= 1 && last_rx_len[0] == len + 2 && memcmp(last_rx_data[0], ax25, (size_t)len) == 0);
	CHECK(matched, "12 kHz loopback %-14s (tx=%d samples, rx=%d)", label, cap_frames, rx_count[0]);
	return matched;
}

int main(void)
{
	nonGUIMode = 1;
	AGWServ = 1;
	KISSServ = 0;
	UsingLeft = 1;
	soundChannel[0] = LEFT;
	speed[0] = SPEED_1200;
	rx_freq[0] = tx_freq[0] = 1700;
	RsCreate();
	detector_init();
	KISS_init();
	ax25_init();
	il2p_init(1);

	/* 1. Standard SoundModem 1.14 modes at 12 kHz */
	test_std_mode(SPEED_300,   "AFSK 300bd");
	test_std_mode(SPEED_1200,  "AFSK 1200bd");
	test_std_mode(SPEED_P1200, "BPSK 1200bd");
	test_std_mode(SPEED_Q2400, "QPSK 2400bd");

	/* 2. Mixed mode at 48 kHz: Ch A = AFSK 1200 (Left), Ch B = G3RUH 9600 (Right) */
	{
		unsigned char ax_a[128], ax_b[128];
		int len_a = build_ax25_ui(ax_a, "N0AFSK", "MIX", "MIXED_CHANNEL_A_AFSK1200");
		int len_b = build_ax25_ui(ax_b, "N0RUH",  "MIX", "MIXED_CHANNEL_B_G3RUH9600");
		static short saved_left[MAX_CAP_FRAMES];
		int left_len = 0, right_len = 0;

		using48000 = 1;
		SampleRate = 48000;
		RX_Samplerate = 48000;
		TX_Samplerate = 48000;
		SendSize = 4096;
		rx_bufsize = 512;
		tx_bufsize = 512;
		UsingLeft = 1;
		UsingRight = 1;
		UsingBothChannels = 1;
		soundChannel[0] = LEFT;
		soundChannel[1] = RIGHT;
		soundChannel[2] = soundChannel[3] = 0;
		modemtoSoundLR[0] = 0;
		modemtoSoundLR[1] = 1;
		rx_freq[0] = tx_freq[0] = 1700;
		txdelay[0] = 250; txdelay[1] = 100;
		txtail[0] = 50;   txtail[1] = 50;

		set_speed(0, SPEED_1200);
		set_speed(1, SPEED_RUH96);
		rs_reset();

		/* Modulate Ch A (AFSK 1200 upsampled 12->48 kHz onto Left) */
		queue_tx_frame(0, ax_a, len_a);
		run_tx_to_completion(0);
		left_len = cap_frames;
		for (int i = 0; i < left_len; i++)
			saved_left[i] = cap_stereo[2 * i];

		/* Modulate Ch B (G3RUH 9600 at 48 kHz onto Right) */
		queue_tx_frame(1, ax_b, len_b);
		run_tx_to_completion(1);
		right_len = cap_frames;

		/* Combine Left (AFSK 1200) and Right (G3RUH 9600) into one stereo stream */
		int comb = left_len > right_len ? left_len : right_len;
		for (int i = 0; i < comb; i++)
		{
			cap_stereo[2 * i]     = (i < left_len)  ? saved_left[i] : 0;
			cap_stereo[2 * i + 1] = (i < right_len) ? cap_stereo[2 * i + 1] : 0;
		}
		cap_frames = comb;

		rx_count[0] = rx_count[1] = 0;
		last_rx_len[0] = last_rx_len[1] = 0;
		rs_reset();
		feed_captured_rx(2048);

		CHECK(rx_count[0] >= 1 && last_rx_len[0] == len_a + 2 && memcmp(last_rx_data[0], ax_a, (size_t)len_a) == 0,
			"mixed 48 kHz Ch A (AFSK 1200) decoded intact (rx=%d)", rx_count[0]);
		CHECK(rx_count[1] >= 1 && last_rx_len[1] == len_b + 2 && memcmp(last_rx_data[1], ax_b, (size_t)len_b) == 0,
			"mixed 48 kHz Ch B (G3RUH 9600) decoded intact (rx=%d)", rx_count[1]);
	}

	/* 3. AGWPE host interface: R (version), G (port info), k (raw enable), K (raw TX -> RX) */
	{
		unsigned char hdr[36];
		unsigned char kpkt[36 + 1 + 128];
		unsigned char ax_agw[128];
		int ax_len = build_ax25_ui(ax_agw, "N0AGW", "TEST", "AGWPE_RAW_ROUNDTRIP");

		/* Switch back to clean 12 kHz AFSK 1200 on port 0 */
		using48000 = 0;
		SampleRate = 12000;
		RX_Samplerate = 12000;
		TX_Samplerate = 12000;
		SendSize = 1024;
		UsingLeft = 1;
		UsingRight = 0;
		UsingBothChannels = 0;
		soundChannel[0] = LEFT;
		soundChannel[1] = 0;
		set_speed(0, SPEED_1200);

		AGW_add_socket(TEST_AGW_SOCK);

		/* 'R': version request */
		make_agw_hdr(hdr, 0, 'R', 0);
		AGW_explode_frame(TEST_AGW_SOCK, hdr, 36);
		CHECK(agw_got_R == 1, "AGW 'R' version inquiry replied");

		/* 'G': port info request */
		make_agw_hdr(hdr, 0, 'G', 0);
		AGW_explode_frame(TEST_AGW_SOCK, hdr, 36);
		CHECK(agw_got_G == 1 && strstr(agw_port_info, "Port1") != NULL,
			"AGW 'G' port info replied: \"%s\"", agw_port_info);

		/* 'k': enable raw AX.25 frames */
		make_agw_hdr(hdr, 0, 'k', 0);
		AGW_explode_frame(TEST_AGW_SOCK, hdr, 36);

		/* 'K': send raw AX.25 frame (1-byte KISS control prefix + AX.25 bytes) */
		make_agw_hdr(kpkt, 0, 'K', (unsigned int)(ax_len + 1));
		kpkt[36] = 0x00;
		memcpy(kpkt + 37, ax_agw, (size_t)ax_len);
		AGW_explode_frame(TEST_AGW_SOCK, kpkt, 36 + 1 + ax_len);
		CHECK(all_frame_buf[0].Count == 1, "AGW 'K' queued TX frame onto channel 0");

		/* Modulate the AGW-queued frame, loop back to RX, and check AGW 'K' delivery */
		agw_got_K = 0;
		agw_last_K_len = 0;
		run_tx_to_completion(0);
		feed_captured_rx(512);
		CHECK(agw_got_K >= 1 && agw_last_K_len == ax_len + 1 &&
			memcmp(agw_last_K + 1, ax_agw, (size_t)ax_len) == 0,
			"AGW 'K' raw RX frame delivered intact (count=%d, len=%d)", agw_got_K, agw_last_K_len);

		AGW_del_socket(TEST_AGW_SOCK);
	}

	printf("%s (%d failures)\n", failures ? "FAILED" : "PASSED", failures);
	return failures != 0;
}
