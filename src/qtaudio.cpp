/* Sound card access through Qt Multimedia, used instead of ALSA/OSS/Pulse
 * where those don't exist (macOS, where Qt uses Core Audio). Provides the
 * same C functions as ALSASound.c, so the modem core is unchanged.
 *
 * The card always runs at 48 kHz stereo 16-bit (every Core Audio device
 * supports 48 kHz); 12 kHz modems go through the existing 48k<->12k
 * resampler (see SMP_CARD_ALWAYS_48K). Qt's audio objects live in their own
 * thread with an event loop; the modem thread exchanges samples with them
 * through two locked ring buffers.
 *
 * Part of SoundModem Port, GPL-3.0-or-later.
 */

#include <QAudioDeviceInfo>
#include <QAudioInput>
#include <QAudioOutput>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QIODevice>
#include <QMutex>
#include <QThread>
#include <QVector>

#include <string.h>

#include "UZ7HOStuff.h"

extern "C"
{
	// Same globals as ALSASound.c

	char CaptureDevice[256] = "default";
	char PlaybackDevice[256] = "default";
	int CaptureIndex = 0;
	int PlayBackIndex = 0;
	char CaptureNames[256][256] = { "" };
	char PlaybackNames[256][256] = { "" };
	char CaptureLabels[256][256] = { "" };
	char PlaybackLabels[256][256] = { "" };
	int PlaybackCount = 0;
	int CaptureCount = 0;
	UCHAR CurrentLevel = 0;
	UCHAR CurrentLevelR = 0;
	int useTimedPTT = 0;

	extern short buffer[2][4096 * 2];		// Linux.c
	extern short inbuffer[2048 * 2];
	extern short * DMABuffer;
	extern int Number;
	extern int ReceiveSize;
	extern int SampleRate;
	extern int SoundMode;
	extern int using48000;
	extern int SoundIsPlaying;
	extern int Capturing;
	extern int Loopback;

	void ProcessNewSamples(short * Samples, int nSamples);
	void Debugprintf(const char * format, ...);
	void txSleep(int mS);
	short * SendtoCard(short * buf, int n);
	unsigned int getTicks();
}

static const int CardRate = 48000;

// Interleaved stereo int16 frames, shared between the modem thread and the
// audio thread.
class FrameRing
{
public:
	explicit FrameRing(int frames) : data(frames * 2) {}

	int count() { QMutexLocker l(&m); return used; }
	int space() { QMutexLocker l(&m); return data.size() / 2 - used; }
	void clear() { QMutexLocker l(&m); used = 0; head = 0; }

	// Store frames; if full, the oldest are dropped (keeps RX current).
	void put(const short * f, int n)
	{
		QMutexLocker l(&m);
		int cap = data.size() / 2;

		for (int i = 0; i < n; i++)
		{
			int tail = (head + used) % cap;
			data[tail * 2] = f[i * 2];
			data[tail * 2 + 1] = f[i * 2 + 1];
			if (used < cap)
				used++;
			else
				head = (head + 1) % cap;
		}
	}

	int take(short * f, int n)
	{
		QMutexLocker l(&m);
		int cap = data.size() / 2;
		n = qMin(n, used);

		for (int i = 0; i < n; i++)
		{
			f[i * 2] = data[head * 2];
			f[i * 2 + 1] = data[head * 2 + 1];
			head = (head + 1) % cap;
		}
		used -= n;
		return n;
	}

private:
	QMutex m;
	QVector<short> data;
	int head = 0, used = 0;
};

static FrameRing rxRing(CardRate * 2);		// 2 s
static FrameRing txRing(CardRate * 2);

// Convert between the card's format and our stereo int16 frames.

static int bytesPerFrame(const QAudioFormat & f)
{
	return f.channelCount() * f.sampleSize() / 8;
}

static short readSample(const QAudioFormat & f, const char * p)
{
	if (f.sampleType() == QAudioFormat::Float)
	{
		float v;
		memcpy(&v, p, 4);
		return (short)qBound(-32768.0f, v * 32767.0f, 32767.0f);
	}
	short v;
	memcpy(&v, p, 2);
	return v;
}

static void writeSample(const QAudioFormat & f, char * p, short s)
{
	if (f.sampleType() == QAudioFormat::Float)
	{
		float v = s / 32768.0f;
		memcpy(p, &v, 4);
	}
	else
		memcpy(p, &s, 2);
}

// Sound card input writes here.
class RxSink : public QIODevice
{
public:
	QAudioFormat fmt;

	qint64 writeData(const char * data, qint64 len) override
	{
		int bpf = bytesPerFrame(fmt), ss = fmt.sampleSize() / 8;
		int n = int(len / bpf);
		QVector<short> frames(n * 2);

		for (int i = 0; i < n; i++)
		{
			const char * p = data + i * bpf;
			frames[i * 2] = readSample(fmt, p);
			frames[i * 2 + 1] = fmt.channelCount() > 1 ? readSample(fmt, p + ss) : frames[i * 2];
		}
		rxRing.put(frames.constData(), n);
		return len;
	}

	qint64 readData(char *, qint64) override { return 0; }
};

// Sound card output reads from here; silence when there is nothing to send.
class TxSource : public QIODevice
{
public:
	QAudioFormat fmt;

	bool isSequential() const override { return true; }
	qint64 bytesAvailable() const override { return 1 << 20; }

	qint64 readData(char * data, qint64 maxlen) override
	{
		int bpf = bytesPerFrame(fmt), ss = fmt.sampleSize() / 8;
		int n = int(maxlen / bpf);
		QVector<short> frames(n * 2, 0);

		txRing.take(frames.data(), n);

		for (int i = 0; i < n; i++)
		{
			char * p = data + i * bpf;
			short l = frames[i * 2], r = frames[i * 2 + 1];

			if (fmt.channelCount() > 1)
			{
				writeSample(fmt, p, l);
				writeSample(fmt, p + ss, r);
				for (int c = 2; c < fmt.channelCount(); c++)
					writeSample(fmt, p + c * ss, 0);
			}
			else
				writeSample(fmt, p, (short)qBound(-32768, l + r, 32767));
		}
		return qint64(n) * bpf;
	}

	qint64 writeData(const char *, qint64) override { return -1; }
};

static QAudioDeviceInfo findDevice(QAudio::Mode mode, const char * name)
{
	if (name && *name && strcmp(name, "default") != 0)
		for (const QAudioDeviceInfo & d : QAudioDeviceInfo::availableDevices(mode))
			if (d.deviceName() == QString::fromUtf8(name))
				return d;

	return mode == QAudio::AudioInput ? QAudioDeviceInfo::defaultInputDevice() : QAudioDeviceInfo::defaultOutputDevice();
}

// Our preferred format, or the closest the device offers at 48 kHz.
static bool chooseFormat(const QAudioDeviceInfo & dev, QAudioFormat & fmt)
{
	fmt.setSampleRate(CardRate);
	fmt.setChannelCount(2);
	fmt.setSampleSize(16);
	fmt.setCodec("audio/pcm");
	fmt.setByteOrder(QAudioFormat::LittleEndian);
	fmt.setSampleType(QAudioFormat::SignedInt);

	if (dev.isFormatSupported(fmt))
		return true;

	QAudioFormat near = dev.nearestFormat(fmt);
	bool usable = near.sampleRate() == CardRate && near.byteOrder() == QAudioFormat::LittleEndian &&
		((near.sampleType() == QAudioFormat::SignedInt && near.sampleSize() == 16) ||
		 (near.sampleType() == QAudioFormat::Float && near.sampleSize() == 32));

	if (usable)
		fmt = near;
	return usable;
}

// Owns the Qt audio objects; lives in the audio thread.
class AudioEngine : public QObject
{
public:
	QAudioInput * input = nullptr;
	QAudioOutput * output = nullptr;
	RxSink rx;
	TxSource tx;
	int outBufferMs = 0;

	bool open(const char * capName, const char * playName)
	{
		close();

		QAudioDeviceInfo in = findDevice(QAudio::AudioInput, capName);
		QAudioDeviceInfo out = findDevice(QAudio::AudioOutput, playName);
		bool ok = true;

		if (!in.isNull() && chooseFormat(in, rx.fmt))
		{
			input = new QAudioInput(in, rx.fmt, this);
			input->setBufferSize(CardRate * bytesPerFrame(rx.fmt) / 10);
			rx.open(QIODevice::WriteOnly);
			input->start(&rx);
			Debugprintf("Capture %s: %d Hz, %d ch, state %d error %d", in.deviceName().toUtf8().constData(),
				rx.fmt.sampleRate(), rx.fmt.channelCount(), input->state(), input->error());
		}
		else
		{
			Debugprintf("Capture device \"%s\" can't be opened at 48000 Hz", capName);
			ok = false;
		}

		if (!out.isNull() && chooseFormat(out, tx.fmt))
		{
			output = new QAudioOutput(out, tx.fmt, this);
			output->setBufferSize(CardRate * bytesPerFrame(tx.fmt) / 10);
			tx.open(QIODevice::ReadOnly);
			output->start(&tx);
			outBufferMs = output->bufferSize() * 1000 / (CardRate * bytesPerFrame(tx.fmt));
			Debugprintf("Playback %s: %d Hz, %d ch, buffer %d ms, state %d error %d", out.deviceName().toUtf8().constData(),
				tx.fmt.sampleRate(), tx.fmt.channelCount(), outBufferMs, output->state(), output->error());
		}
		else
		{
			Debugprintf("Playback device \"%s\" can't be opened at 48000 Hz", playName);
			ok = false;
		}

		return ok;
	}

	void close()
	{
		if (input)
		{
			input->stop();
			delete input;
			input = nullptr;
		}
		if (output)
		{
			output->stop();
			delete output;
			output = nullptr;
		}
		rx.close();
		tx.close();
		rxRing.clear();
		txRing.clear();
	}

	bool playing() const { return output && output->state() != QAudio::StoppedState; }
};

static QThread * audioThread;
static AudioEngine * engine;

template <class F> static void inAudioThread(F f)
{
	if (!audioThread)
	{
		audioThread = new QThread;
		audioThread->setObjectName("audio");
		audioThread->start();
		engine = new AudioEngine;
		engine->moveToThread(audioThread);
	}

	if (QThread::currentThread() == audioThread)
		f();
	else
		QMetaObject::invokeMethod(engine, f, Qt::BlockingQueuedConnection);
}

extern "C" void GetSoundDevices()
{
	inAudioThread([] {
		CaptureCount = 0;
		for (const QAudioDeviceInfo & d : QAudioDeviceInfo::availableDevices(QAudio::AudioInput))
			if (CaptureCount < 256)
			{
				strncpy(CaptureNames[CaptureCount], d.deviceName().toUtf8().constData(), 255);
				CaptureLabels[CaptureCount++][0] = 0;
			}

		PlaybackCount = 0;
		for (const QAudioDeviceInfo & d : QAudioDeviceInfo::availableDevices(QAudio::AudioOutput))
			if (PlaybackCount < 256)
			{
				strncpy(PlaybackNames[PlaybackCount], d.deviceName().toUtf8().constData(), 255);
				PlaybackLabels[PlaybackCount++][0] = 0;
			}
	});
}

extern "C" short * SoundInit()
{
	return &buffer[0][0];
}

extern "C" int InitSound(BOOL Quiet)
{
	(void)Quiet;
	bool ok = false;

	if (SoundMode == 3)
	{
		// Sound over UDP: no sound card. Same as ALSASound.c in this mode.
		ReceiveSize = using48000 ? 2048 : 512;
		SampleRate = using48000 ? 48000 : 12000;
		DMABuffer = SoundInit();
		return TRUE;
	}

	ReceiveSize = 2048;		// 48 kHz frames per receive block (see SMP_CARD_ALWAYS_48K)
	SampleRate = CardRate;

	GetSoundDevices();
	inAudioThread([&ok] { ok = engine->open(CaptureDevice, PlaybackDevice); });

	printf("InitSound %s %s\n", CaptureDevice, PlaybackDevice);

	DMABuffer = SoundInit();
	return ok;
}

extern "C" void CloseSound()
{
	if (engine)
		inAudioThread([] { engine->close(); });
}

static int levelMinL, levelMaxL, levelMinR, levelMaxR;
static unsigned int lastLevel;

extern "C" void PollReceivedSamples()
{
	while (rxRing.count() >= ReceiveSize)
	{
		rxRing.take(inbuffer, ReceiveSize);

		for (int i = 0; i < ReceiveSize; i++)
		{
			short l = inbuffer[i * 2], r = inbuffer[i * 2 + 1];
			levelMinL = qMin(levelMinL, int(l)); levelMaxL = qMax(levelMaxL, int(l));
			levelMinR = qMin(levelMinR, int(r)); levelMaxR = qMax(levelMaxR, int(r));
		}

		CurrentLevel = ((levelMaxL - levelMinL) * 75) / 32768;	// Scale to 150 max
		CurrentLevelR = ((levelMaxR - levelMinR) * 75) / 32768;

		unsigned int now = getTicks();
		if (now - lastLevel > 2000)
		{
			lastLevel = now;
			levelMinL = levelMaxL = levelMinR = levelMaxR = 0;
		}

		ProcessNewSamples(inbuffer, ReceiveSize);
	}
}

extern "C" int SoundCardWrite(short * input, int nSamples)
{
	if (!engine || !engine->playing())
		return 0;		// no output device: drop rather than block forever

	// Keep at most about one second queued, like the ALSA code.
	QElapsedTimer t;
	t.start();
	while (txRing.space() < nSamples || CardRate * 2 - txRing.space() > CardRate)
	{
		if (t.elapsed() > 3000)
		{
			Debugprintf("Sound output stalled; dropping %d samples", nSamples);
			return 0;
		}
		txSleep(10);
	}

	txRing.put(input, nSamples);
	return nSamples;
}

extern "C" void StopCapture()
{
	Capturing = FALSE;
}

extern "C" void StartCapture()
{
	Capturing = TRUE;
}

// End of a transmission: send what's left and wait until it has played.
extern "C" void SoundFlush()
{
	SendtoCard(&buffer[0][0], Number);

	QElapsedTimer t;
	t.start();
	int limit = txRing.count() * 1000 / CardRate + 2000;

	while (txRing.count() > 0 && t.elapsed() < limit && engine && engine->playing())
		txSleep(10);

	if (engine)
		txSleep(engine->outBufferMs + 20);		// let the card play out its own buffer

	SoundIsPlaying = FALSE;
	Number = 0;
	memset(buffer, 0, sizeof(buffer));
	DMABuffer = &buffer[0][0];
	StartCapture();
}

// PulseAudio isn't used with this backend (Linux.c/tcpCode.cpp reference it).
extern "C" void * initPulse()
{
	return nullptr;
}
