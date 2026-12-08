/*
Copyright (C) 2019-2020 Andrei Kopanchuk UZ7HO

This file is part of QtSoundModem

QtSoundModem is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

QtSoundModem is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with QtSoundModem.  If not, see http://www.gnu.org/licenses

*/

// UZ7HO Soundmodem Port by John Wiseman G8BPQ



#include "QtSoundModem.h"
#include <QtWidgets/QApplication>
#include "UZ7HOStuff.h"
#include "hs_modes.h"
#include "hs_sat.h"
#include "smp_settings.h"
#include <QDir>

extern "C" void hs_sat_app_sink(int chan, const char * tag, const unsigned char * data, int len);

extern "C" int nonGUIMode;
extern "C" int SoundMode;

extern void getSettings();
extern void saveSettings();
extern int Closing;

workerThread *t;
serialThread *serial;
mynet m1;

QCoreApplication * a;		

QtSoundModem * w;


int main(int argc, char *argv[])
{
	char Title[128];
	QString Response;
	const char * importFile = NULL;
	bool configGiven = false;

	// Arguments, in any order:
	//   nogui                 run without the GUI (AGW/KISS server only)
	//   --config FILE         settings file (default QtSoundModem.ini)
	//   --import FILE         copy settings from an original soundmodem.ini
	//                         or hs_soundmodem.ini into the settings file
	//   --help

	for (int i = 1; i < argc; i++)
	{
		if (strcmp(argv[i], "nogui") == 0)
			nonGUIMode = 1;
		else if (strcmp(argv[i], "--config") == 0 && i + 1 < argc)
		{
			smpConfigFile = QString::fromLocal8Bit(argv[++i]);
			configGiven = true;
		}
		else if (strcmp(argv[i], "--import") == 0 && i + 1 < argc)
			importFile = argv[++i];
		else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0)
		{
			printf("usage: %s [nogui] [--config FILE] [--import FILE]\n"
				"  nogui          run without the GUI (AGW/KISS server only)\n"
				"  --config FILE  settings file (default QtSoundModem.ini)\n"
				"  --import FILE  copy settings from an original UZ7HO soundmodem.ini\n"
				"                 or hs_soundmodem.ini into the settings file, then start\n", argv[0]);
			return 0;
		}
		// anything else is left for Qt (e.g. -platform offscreen)
	}

	if (nonGUIMode)
		sprintf(Title, "QtSoundModem Version %s Running in non-GUI Mode", VersionString);
	else
		sprintf(Title, "QtSoundModem Version %s Running in GUI Mode", VersionString);

	qDebug() << Title;



	if (nonGUIMode)
		a = new QCoreApplication(argc, argv);
	else
		a = new QApplication(argc, argv);			// GUI version

#ifdef __APPLE__
	// An app opened from Finder starts in "/", which isn't writable. Keep
	// settings and logs in ~/Library/Application Support/SoundModem instead.
	if (!configGiven)
	{
		QString dir = QDir::homePath() + "/Library/Application Support/SoundModem";

		QDir().mkpath(dir);
		QDir::setCurrent(dir);
	}
#else
	(void)configGiven;
#endif

	if (importFile)
	{
		QString report;
		bool ok = smpImportIni(QString::fromLocal8Bit(importFile), &report);

		printf("%s\n", report.toLocal8Bit().constData());
		fflush(stdout);
		if (!ok)
			return 1;
	}

	getSettings();

	// Choose 12K or 48K before audio starts. Upstream decided this only in
	// the GUI window's constructor, so in nogui mode G3RUH and the other
	// high-speed modes ran at 12K and could not work.
	using48000 = SMP_CARD_ALWAYS_48K && SoundMode != 3;
	ReceiveSize = using48000 ? 2048 : 512;
	SendSize = using48000 ? 4096 : 1024;

	for (int i = 0; i < 4; i++)
	{
		if (soundChannel[i] && hs_speed_needs_48k(speed[i]))
		{
			using48000 = 1;
			ReceiveSize = 2048;
			SendSize = 4096;
		}
	}

	hs_sat_sink = hs_sat_app_sink;		// satellite frames -> KISS + monitor

	t = new workerThread;

	if (nonGUIMode == 0)
	{
		w = new QtSoundModem();

		char Title[128];
		sprintf(Title, "QtSoundModem Version %s Ports %d%s/%d%s", VersionString, AGWPort, AGWServ ? "*" : "", KISSPort, KISSServ ? "*" : "");
		w->setWindowTitle(Title);

		w->show();
	}

	QObject::connect(&m1, SIGNAL(HLSetPTT(int)), &m1, SLOT(doHLSetPTT(int)), Qt::QueuedConnection);
	QObject::connect(&m1, SIGNAL(FLRigSetPTT(int)), &m1, SLOT(doFLRigSetPTT(int)), Qt::QueuedConnection);
	QObject::connect(&m1, SIGNAL(mgmtSetPTT(int, int)), &m1, SLOT(domgmtSetPTT(int, int)), Qt::QueuedConnection);


	QObject::connect(&m1, SIGNAL(startTimer(int)), &m1, SLOT(dostartTimer(int)), Qt::QueuedConnection);
	QObject::connect(&m1, SIGNAL(stopTimer()), &m1, SLOT(dostopTimer()), Qt::QueuedConnection);

	t->start();				// This runs init

	m1.start();				// Start TCP 

	return a->exec();

}

