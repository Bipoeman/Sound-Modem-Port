/* Tests for importing original UZ7HO soundmodem.ini and hs_soundmodem.ini. */
#include <stdio.h>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextStream>
#include "smp_settings.h"
#include "UZ7HOStuff.h"
#include "hs_modes.h"

static int failures;
#define CHECK(c, ...) do { printf((c) ? "ok:   " : "FAIL: "); printf(__VA_ARGS__); printf("\n"); if (!(c)) failures++; } while (0)

static bool writeText(const QString &path, const char *text)
{
	QFile f(path);
	if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
		return false;
	QTextStream(&f) << text;
	return true;
}

int main(void)
{
	QTemporaryDir tmp;
	CHECK(tmp.isValid(), "created temporary directory");
	if (!tmp.isValid())
		return 1;

	/* 1. Missing file returns false with a diagnostic report. */
	{
		QString report;
		smpConfigFile = tmp.filePath(QStringLiteral("missing_out.ini"));
		bool ok = smpImportIni(tmp.filePath(QStringLiteral("no_such_file.ini")), &report);
		CHECK(!ok && !report.isEmpty(), "missing source file fails cleanly");
	}

	/* 2. SoundModem 1.14 ini: single channel, PTT=NONE, comma list, skipped keys. */
	{
		QString src = tmp.filePath(QStringLiteral("soundmodem.ini"));
		QString dst = tmp.filePath(QStringLiteral("out_sm.ini"));
		bool wrote = writeText(src,
			"[Init]\n"
			"PTT=NONE\n"
			"SndRXDevice=6\n"
			"SndTXDevice=5\n"
			"SndRXDeviceName=MyRXCard\n"
			"SndTXDeviceName=MyTXCard\n"
			"RXSampleRate=11025\n"
			"TXSampleRate=11025\n"
			"DualChan=0\n"
			"DualPTT=1\n"
			"[AX25_A]\n"
			"Maxframe=3\n"
			"ExcludeCallsigns=N0CALL,TEST-1\n"
			"FX25=1\n"
			"[Modem]\n"
			"ModemType1=4\n"
			"ModemType2=1\n"
			"DCDThreshold=32\n"
			"[AGWHost]\n"
			"Server=1\n"
			"Port=8000\n"
			"[KISS]\n"
			"Server=1\n"
			"Port=8100\n");
		CHECK(wrote, "wrote SoundModem 1.14 fixture");

		smpConfigFile = dst;
		QString report;
		bool ok = smpImportIni(src, &report);
		CHECK(ok, "imported SoundModem 1.14 ini");

		QSettings out(dst, QSettings::IniFormat);
		CHECK(out.value("Init/PTT").toString() == "None", "PTT=NONE mapped to None");
		CHECK(!out.contains("Init/SndRXDevice") && !out.contains("Init/RXSampleRate"),
			"device indices and sample rates skipped");
		CHECK(out.value("Init/SndRXDeviceName").toString() == "MyRXCard", "device name preserved");
		CHECK(out.value("Modem/soundChannel1").toInt() == 1 && out.value("Modem/soundChannel2").toInt() == 0,
			"DualChan=0 maps to channel A left, B off");
		CHECK(out.value("Modem/ModemType1").toInt() == 4 && out.value("Modem/ModemType2").toInt() == 1,
			"SoundModem 1.14 modem types kept");
		CHECK(out.value("AX25_A/ExcludeCallsigns").toStringList().join(",") == "N0CALL,TEST-1",
			"comma-separated values preserved");
		CHECK(out.value("KISS/Port").toInt() == 8100 && out.value("AGWHost/Port").toInt() == 8000,
			"AGW and KISS ports copied");
	}

	/* 3. HS SoundModem 0.27 ini: dual channel, HS modem remap, Mobitex sync, FullDuplex. */
	{
		QString src = tmp.filePath(QStringLiteral("custom_name.ini"));
		QString dst = tmp.filePath(QStringLiteral("out_hs.ini"));
		bool wrote = writeText(src,
			"[Init]\n"
			"PTT=NONE\n"
			"DualChan=1\n"
			"[AX25_A]\n"
			"FullDuplex=1\n"
			"SlotTime=20\n"
			"[AX25_B]\n"
			"FullDuplex=0\n"
			"[Mobitex]\n"
			"Sync=0x1234ABCD\n"
			"[Modem]\n"
			"ModemType1=18\n"
			"ModemType2=0\n"
			"ModemType3=99\n"
			"[KISS]\n"
			"Server=1\n"
			"Port=8101\n");
		CHECK(wrote, "wrote HS SoundModem 0.27 fixture (renamed)");

		smpConfigFile = dst;
		QString report;
		bool ok = smpImportIni(src, &report);
		CHECK(ok, "imported HS SoundModem 0.27 ini");
		CHECK(report.contains("HS SoundModem"), "HS format detected from contents even when renamed");

		QSettings out(dst, QSettings::IniFormat);
		CHECK(out.value("Modem/soundChannel1").toInt() == 1 && out.value("Modem/soundChannel2").toInt() == 2,
			"DualChan=1 maps to channel A left, B right");
		CHECK(out.value("Modem/ModemType1").toInt() == SPEED_RUH24,
			"HS ModemType1=18 remapped to SPEED_RUH24");
		CHECK(out.value("Modem/ModemType2").toInt() == SPEED_RUH96,
			"HS ModemType2=0 remapped to SPEED_RUH96");
		CHECK(!out.contains("Modem/ModemType3"), "unrecognised HS ModemType3 skipped");
		CHECK(out.value("Mobitex/Sync").toString() == "0x1234ABCD", "Mobitex/Sync copied");
		CHECK(out.value("AX25_A/FullDuplex").toInt() == 1 && out.value("AX25_B/FullDuplex").toInt() == 0,
			"per-channel FullDuplex copied");
		CHECK(out.value("KISS/Port").toInt() == 8101, "KISS port 8101 copied");
	}

	printf("%s (%d failures)\n", failures ? "FAILED" : "PASSED", failures);
	return failures != 0;
}
